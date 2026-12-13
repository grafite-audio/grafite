"""Private local HTTP client support; not yet the public Python SDK."""

import http.client
import json
import re


def _pairs(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError("duplicate JSON member")
        result[key] = value
    return result


def _invalid_constant(value):
    raise ValueError("nonfinite JSON constant: " + value)


def request(port, token, method, path, payload=None):
    connection = http.client.HTTPConnection("127.0.0.1", port, timeout=3)
    try:
        headers = {"Authorization": "Bearer " + token}
        body = None
        if payload is not None:
            body = json.dumps(payload, allow_nan=False, separators=(",", ":"))
            headers["Content-Type"] = "application/json"
        connection.request(method, path, body=body, headers=headers)
        response = connection.getresponse()
        raw = response.read(65537)
        limit = 61440 if path.startswith("/v2/") else 65536
        if len(raw) > limit:
            raise ValueError("response exceeds local protocol budget")
        data = json.loads(raw.decode("utf-8"), object_pairs_hook=_pairs,
                          parse_constant=_invalid_constant)
        if not 200 <= response.status < 300:
            raise RuntimeError("HTTP {}: {}".format(response.status, data))
        return data
    finally:
        connection.close()


class LocalSession:
    """One generation-bound CLI connection. No automatic replay."""

    def __init__(self, port, token):
        self.port = port
        self.token = token
        self.capabilities = self.call("GET", "capabilities")
        caps = self.capabilities
        if (not isinstance(caps, dict) or caps.get("protocol_version") != "1.0" or
                caps.get("http_api_version") != 2 or
                not re.fullmatch(r"[0-9a-f]{32}", caps.get("generation", ""))):
            raise RuntimeError("unsupported control contract")
        self.generation = caps["generation"]
        self.envelope = {"protocol_version": "1.0", "generation": self.generation}

    def call(self, method, path, payload=None):
        return request(self.port, self.token, method, "/v2/" + path, payload)

    def read(self, path, offset=None):
        query = "?generation=" + self.generation
        if offset is not None:
            query += "&offset=" + str(offset)
        result = self.call("GET", path + query)
        if result.get("generation") != self.generation:
            raise RuntimeError("read generation mismatch")
        return result

    def pages(self, path):
        # Keep snapshot metadata per page. Never pretend that an
        # enumeration of mutable values is an atomic snapshot.
        pages, offset, total = [], 0, None
        while True:
            p = self.read(path, offset)
            items = p["items"]
            if total is None:
                total = p["total"]
                if type(total) is not int or not 0 <= total <= 2048:
                    raise RuntimeError("invalid resource count")
            if p["total"] != total or p["offset"] != offset or len(items) > 64:
                raise RuntimeError("invalid page")
            pages.append(p)
            nxt = p["next_offset"]
            if nxt is None:
                if offset + len(items) != total:
                    raise RuntimeError("incomplete enumeration")
                return pages
            if (type(nxt) is not int or not items or
                    nxt != offset + len(items) or nxt >= total):
                raise RuntimeError("invalid next offset")
            offset = nxt

    def submit_once(self, command):
        registration = self.call("POST", "streams/open", self.envelope)
        sid = registration["stream_id"]
        if (registration.get("generation") != self.generation or
                registration.get("next_sequence") != "1" or
                not isinstance(sid, str) or not re.fullmatch(r"[1-9][0-9]{0,19}", sid)
                or int(sid) > 2**64 - 1):
            raise RuntimeError("invalid stream registration")
        payload = dict(self.envelope, stream_id=sid, sequence="1", command=command)
        # On an uncertain submission do not reopen, close or replay: the
        # retained outcome can expire. Report uncertainty to the operator.
        try:
            receipt = self.call("POST", "commands", payload)
            if (not isinstance(receipt, dict) or
                    receipt.get("generation") != self.generation or
                    receipt.get("stream_id") != sid or receipt.get("sequence") != "1" or
                    not isinstance(receipt.get("outcome"), dict) or
                    receipt["outcome"].get("kind") not in
                    ("queued", "operation", "rejected", "indeterminate")):
                raise RuntimeError("receipt identity mismatch")
        except (OSError, ValueError, RuntimeError, http.client.HTTPException) as e:
            raise RuntimeError("submission outcome uncertain; not retried: {}".format(e)) from e
        # A known receipt must not be hidden by a failed best-effort close.
        try:
            self.call("POST", "streams/close", dict(self.envelope, stream_id=sid))
        except (OSError, ValueError, RuntimeError, http.client.HTTPException):
            # The bounded server ledger expires the abandoned stream.
            pass
        return receipt

    def shutdown(self):
        return self.call("POST", "shutdown", self.envelope)
