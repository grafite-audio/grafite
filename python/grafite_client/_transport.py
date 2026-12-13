"""Private bounded HTTP/1.1 client for numeric IPv4 loopback."""

import json
import math
import re
import socket
import time


class ClientError(RuntimeError):
    """Client-side or protocol failure."""


class TransportError(ClientError):
    """No trustworthy response was obtained."""


class ProtocolError(ClientError):
    """A response violates the wire contract."""


class RemoteError(ClientError):
    """An explicit outer error response, not an admission receipt."""

    def __init__(self, status, code):
        super().__init__("HTTP {}: {}".format(status, code))
        self.status = status
        self.code = code


def _pairs(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError("duplicate member")
        result[key] = value
    return result


def _real(text):
    value = float(text)
    if not math.isfinite(value):
        raise ValueError("nonfinite number")
    return value


def _constant(_):
    raise ValueError("nonfinite constant")


def _unicode(value):
    if isinstance(value, str):
        value.encode("utf-8", "strict")
    elif isinstance(value, list):
        for item in value:
            _unicode(item)
    elif isinstance(value, dict):
        for key, item in value.items():
            _unicode(key)
            _unicode(item)


def decode(raw):
    try:
        value = json.loads(raw.decode("utf-8"), object_pairs_hook=_pairs,
                           parse_float=_real, parse_constant=_constant)
        _unicode(value)
        if not isinstance(value, dict):
            raise ValueError("expected object")
        return value
    except (ValueError, UnicodeError, RecursionError, OverflowError) as exc:
        raise ProtocolError("invalid JSON response") from exc


class Transport:
    """One bounded request per socket; no redirects or environment proxy."""

    def __init__(self, port, token, timeout=3.0):
        if type(port) is not int or not 1 <= port <= 65535:
            raise ValueError("invalid port")
        if not isinstance(token, str) or not re.fullmatch(r"[A-Za-z0-9_-]{32,128}", token):
            raise ValueError("invalid bearer")
        if (type(timeout) not in (int, float) or not math.isfinite(timeout)
                or timeout <= 0):
            raise ValueError("invalid timeout")
        self._port = port
        self._token = token
        self._timeout = timeout

    def request(self, method, path, body=None):
        if (method not in ("GET", "POST") or not path.startswith("/v2/")
                or len(path) > 512 or any(not 33 <= ord(c) <= 126
                                          or c in "#%\\" for c in path)):
            raise ValueError("invalid local request")
        if body is not None and (method != "POST" or len(body) > 8192):
            raise ValueError("invalid request body")
        head = ("{} {} HTTP/1.1\r\nHost: 127.0.0.1:{}\r\n"
                "Authorization: Bearer {}\r\nConnection: close\r\n").format(
                    method, path, self._port, self._token)
        if body is not None:
            head += "Content-Type: application/json\r\nContent-Length: {}\r\n".format(len(body))
        wire = (head + "\r\n").encode("ascii") + (body or b"")
        deadline = time.monotonic() + self._timeout

        def remaining():
            left = deadline - time.monotonic()
            if left <= 0:
                raise TimeoutError("local request deadline")
            return left

        try:
            with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as peer:
                peer.settimeout(remaining())
                peer.connect(("127.0.0.1", self._port))
                peer.settimeout(remaining())
                peer.sendall(wire)

                def receive(size):
                    peer.settimeout(remaining())
                    data = peer.recv(size)
                    if not data:
                        raise TransportError("incomplete HTTP response")
                    return data

                data = bytearray()
                while b"\r\n\r\n" not in data:
                    if len(data) >= 8192:
                        raise ProtocolError("response header too large")
                    data.extend(receive(min(4096, 8192 - len(data))))
                split = data.index(b"\r\n\r\n") + 4
                lines = bytes(data[:split - 4]).split(b"\r\n")
                if not re.fullmatch(rb"HTTP/1\.1 [1-5][0-9]{2} [\x20-\x7e]+", lines[0]):
                    raise ProtocolError("invalid status line")
                status = int(lines[0][9:12])
                headers = {}
                for line in lines[1:]:
                    name, sep, value = line.partition(b":")
                    name = name.lower()
                    value = value.strip(b" \t")
                    if (not sep or not re.fullmatch(rb"[a-z0-9-]+", name)
                            or not all(32 <= c <= 126 for c in value) or name in headers):
                        raise ProtocolError("invalid or duplicate header")
                    headers[name] = value
                length = headers.get(b"content-length", b"")
                if (not re.fullmatch(rb"0|[1-9][0-9]{0,4}", length)
                        or int(length) > 61440 or split + int(length) > 65536
                        or headers.get(b"content-type") != b"application/json"
                        or headers.get(b"connection", b"").lower() != b"close"
                        or b"transfer-encoding" in headers or b"content-encoding" in headers):
                    raise ProtocolError("invalid response framing")
                size = int(length)
                raw = data[split:]
                if len(raw) > size:
                    raise ProtocolError("excess response bytes")
                while len(raw) < size:
                    raw.extend(receive(min(4096, size - len(raw))))
                result = decode(raw)
                if status >= 400:
                    code = result.get("error")
                    if set(result) != {"error"} or not isinstance(code, str) or not re.fullmatch(
                            r"[a-z][a-z0-9_]{0,127}", code):
                        raise ProtocolError("invalid outer error")
                    raise RemoteError(status, code)
                if status not in (200, 202):
                    raise ProtocolError("unexpected HTTP status")
                return status, result
        except OSError as exc:
            raise TransportError("local HTTP transport failed") from exc
