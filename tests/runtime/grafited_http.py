"""End-to-end local control protocol test (no physical audio or MIDI)."""

import http.client
import json
import os
import re
import secrets
import select
import socket
import subprocess
import sys
import tempfile
import time


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def wait_until(predicate, timeout=4):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        value = predicate()
        if value:
            return value
        time.sleep(0.02)
    raise RuntimeError("Timed out waiting for expected state")


def exercise(binary, demo=False, requested_port=0, count=1):
    token = secrets.token_hex(32)
    env = dict(os.environ, GRAFITED_TOKEN=token)
    with tempfile.TemporaryFile(mode="w+b") as log:
        command = [binary, "--backend=null",
                   "--listen={}".format(requested_port),
                   "--instruments={}".format(count)]
        if demo:
            command.append("--demo")
        proc = subprocess.Popen(command, env=env, stdout=log,
                                stderr=subprocess.STDOUT)
        try:
            def ready():
                require(proc.poll() is None, "Service exited during startup")
                # pread does not move the inherited shared file offset.
                data = os.pread(log.fileno(), 65536, 0)
                match = re.search(rb"grafite_synth http=127\.0\.0\.1:(\d+)", data)
                return int(match.group(1)) if match else None

            port = wait_until(ready)
            host = "127.0.0.1:{}".format(port)
            if requested_port:
                require(port == requested_port, "Unexpected restart port")

            # Reuse of closed connections must not permit two live listeners.
            duplicate = subprocess.run(
                [binary, "--backend=null", "--listen={}".format(port),
                 "--seconds=1"], env=env, capture_output=True, timeout=4)
            require(duplicate.returncode != 0 and
                    ("Local HTTP bind " + host).encode() in duplicate.stderr,
                    "Live duplicate listener was not rejected")

            def request(path, method="GET", code=200, auth=True,
                        headers=None):
                connection = http.client.HTTPConnection(
                    "127.0.0.1", port, timeout=3)
                fields = {"Authorization": "Bearer " + token} if auth else {}
                fields.update(headers or {})
                try:
                    connection.request(method, path, headers=fields)
                    response = connection.getresponse()
                    body = json.loads(response.read())
                    require(response.status == code,
                            "{} {}: expected {}, got {} {}".format(
                                method, path, code, response.status, body))
                    return body
                finally:
                    connection.close()

            # Public assets contain no credential or instrument data. They
            # are embedded and served from this exact origin.
            for path, mime, marker in [
                    ("/", "text/html", b'id="instrument-select"'),
                    ("/", "text/html", b'id="keyboard"'),
                    ("/synth.css", "text/css", b".voice-grid"),
                    ("/synth.js", "text/javascript", b"Authorization")]:
                connection = http.client.HTTPConnection(
                    "127.0.0.1", port, timeout=3)
                try:
                    connection.request("GET", path)
                    response = connection.getresponse()
                    content = response.read()
                    require(response.status == 200 and
                            response.getheader("Content-Type").startswith(mime)
                            and marker in content and
                            token.encode("ascii") not in content,
                            "Incorrect frontend asset: " + path)
                    require("frame-ancestors 'none'" in
                            response.getheader("Content-Security-Policy", "")
                            and response.getheader("Cache-Control") == "no-store",
                            "Missing security headers")
                finally:
                    connection.close()
            request("/", auth=False, headers={"Host": "example.invalid"},
                    code=403)
            request("/synth.js", auth=False,
                    headers={"Origin": "https://example.invalid"}, code=403)
            request("/synth.js", method="POST", auth=False, code=401)
            request("/v1/status", auth=False, code=401)
            request("/../synth.js", auth=False, code=401)
            request("/favicon.ico", auth=False, code=404)

            base = "/v1/instruments/1"
            status = request("/v1/status")
            require(status["api_version"] == 1 and status["running"] and
                    status["global_panic"] and not status["panic_pending"] and
                    "header_timeouts" in status["http"], "Invalid status")
            request("/v1/panic", method="POST", auth=False, code=401)
            request("/v1/panic", code=404)
            require(status["virtual_midi"] == (not demo),
                    "MIDI ownership status")
            require(status["parameter_control"] == (not demo),
                    "Parameter ownership status")
            request("/v1/status", auth=False, code=401)
            request("/v1/status", headers={"Host": "example.invalid"},
                    code=403)
            request("/v1/status", headers={"Origin": "https://example.invalid"},
                    code=403)
            request("/v1/status", headers={"Authorization": "Bearer wrong"},
                    code=401)
            request("/v1/status", headers={"Origin": "http://" + host})
            request("/v1/missing", code=404)
            request("/v1/shutdown", code=404)  # GET cannot mutate
            request("/v1/status", method="OPTIONS", code=405)
            instruments = request("/v1/instruments")["instruments"]
            require([i["id"] for i in instruments] == list(range(1, count + 1))
                    and all(i["graph_id"] == i["id"] for i in instruments),
                    "Unexpected instrument registry")
            require(status["instrument_count"] == count and
                    status["graph_count"] == (count + 1 if count > 1 else 1),
                    "Unexpected graph count")
            require(all(i["virtual_midi"] == (not demo) and
                        i["parameter_control"] == (not demo) and
                        i["panic_control"]
                        for i in instruments), "Unexpected resource capabilities")
            request("/v1/instruments/0/state", code=404)
            request("/v1/instruments/99/state", code=404)
            request("/v1/instruments/99/notes/60?velocity=100", "POST", 404)
            schema = request(base + "/parameters")["parameters"]
            require(len(schema) == 13 and len({p["id"] for p in schema}) == 13,
                    "Unexpected schema")
            first = request(base + "/state")
            wait_until(lambda: request(base + "/state")["frame_end"] >
                       first["frame_end"])

            def panic_complete(resource, before):
                state = request(resource + "/state")
                return (not state["panic_pending"] and
                        state["panic_batches"] > before and
                        not state["active_tails"] and
                        not state["pending_transitions"] and
                        not state["stolen_debt"] and not state["sustain"] and
                        all(v["phase"] == "idle" for v in state["voices"]))

            if demo:
                request(base + "/parameters/10?value=2000", "POST", 409)
                request(base + "/notes/60?velocity=100", "POST", 409)
                before = request(base + "/state")["panic_batches"]
                request(base + "/panic", "POST", 202)
                wait_until(lambda: panic_complete(base, before))
                request(base + "/notes/60?velocity=100", "POST", 409)
            else:
                request(base + "/parameters/10?value=2500", "POST", 202)
                request(base + "/parameters/1?value=0.05", "POST", 202)
                request(base + "/parameters/999?value=1", "POST", 404)
                request(base + "/parameters/10?value=99999", "POST", 422)
                request(base + "/parameters/10?value=nan", "POST", 400)
                request(base + "/parameters/10?value=3&value=4", "POST", 400)
                request(base + "/parameters/10?value=200", "POST", 401,
                        auth=False)
                request(base + "/notes/128?velocity=100", "POST", 400)

                def targets():
                    state = request(base + "/state")
                    values = {p["id"]: p["target"]
                              for p in state["parameters"]}
                    return values[10] == 2500 and values[1] == 0.05

                wait_until(targets)
                request(base + "/notes/60?velocity=100", "POST", 202)
                wait_until(lambda: any(
                    v["phase"] == "active" and v["note"] == 60
                    for v in request(base + "/state")["voices"]))
                request(base + "/notes/60?velocity=0", "POST", 202)
                wait_until(lambda: all(
                    v["phase"] == "idle"
                    for v in request(base + "/state")["voices"]))
                request(base + "/notes/64?velocity=100", "POST", 202)
                wait_until(lambda: any(
                    v["phase"] == "active" and v["note"] == 64
                    for v in request(base + "/state")["voices"]))
                before = request(base + "/state")["panic_batches"]
                request(base + "/panic", "POST", 202)
                wait_until(lambda: panic_complete(base, before))
                require(targets(), "Panic changed parameter targets")

                # Incomplete requests must not monopolize the control owner.
                # A successful fast request while the slow sockets are still
                # open distinguishes this from the old single-slot policy.
                frame = request(base + "/state")["frame_end"]
                with socket.create_connection(("127.0.0.1", port), 2) as slow, \
                        socket.create_connection(("127.0.0.1", port), 2) as other:
                    slow.sendall(b"GET /v1/status HTTP/1.1\r\n")
                    other.sendall(b"GET /v1/status HTTP/1.1\r\n")
                    require(request("/v1/status")["running"],
                            "Fast peer blocked by incomplete requests")
                    readable, _, _ = select.select([slow, other], [], [], 0)
                    require(not readable, "Fast peer waited for slow expiry")
                    # Complete the second request in a later poll.
                    other.sendall(("Host: {}\r\nAuthorization: Bearer {}\r\n\r\n"
                                   .format(host, token)).encode("ascii"))
                    response = http.client.HTTPResponse(other)
                    response.begin()
                    require(response.status == 200 and
                            json.loads(response.read())["running"],
                            "Fragmented request not delivered")
                    response.close()
                    slow.settimeout(3)
                    require(slow.recv(1) == b"", "Slow peer not closed")
                require(request(base + "/state")["frame_end"] > frame,
                        "DSP did not progress")
                # Oversized headers are rejected before the route handler.
                with socket.create_connection(("127.0.0.1", port), 2) as raw:
                    raw.sendall(b"GET /v1/status HTTP/1.1\r\nX-Large: " +
                                b"x" * 8300)
                    response = http.client.HTTPResponse(raw)
                    response.begin()
                    require(response.status == 413, "Header limit not enforced")
                    response.read()
                    response.close()
                with socket.create_connection(("127.0.0.1", port), 2) as raw:
                    raw.sendall(("GET /v1/status HTTP/1.1\r\n"
                                 "Host: {}\r\nHost: {}\r\n"
                                 "Authorization: Bearer {}\r\n\r\n"
                                 .format(host, host, token)).encode("ascii"))
                    require(b"400 Bad Request" in raw.recv(4096),
                            "Duplicate header accepted")

            if count > 1:
                second = "/v1/instruments/2"
                require(request(second + "/parameters")["parameters"] == schema,
                        "Unexpected second schema")
                request(second + "/parameters/10?value=500", "POST", 202)

                def isolated_targets():
                    a = {p["id"]: p["target"]
                         for p in request(base + "/state")["parameters"]}
                    b = {p["id"]: p["target"]
                         for p in request(second + "/state")["parameters"]}
                    return a[10] == 2500 and b[10] == 500

                wait_until(isolated_targets)
                request(base + "/notes/60?velocity=100", "POST", 202)
                request(second + "/notes/67?velocity=100", "POST", 202)

                def active_notes(resource):
                    return {v["note"] for v in request(resource + "/state")["voices"]
                            if v["phase"] == "active"}

                wait_until(lambda: active_notes(base) == {60} and
                           active_notes(second) == {67})
                before = request(second + "/state")["panic_batches"]
                request(second + "/panic", "POST", 202)
                wait_until(lambda: panic_complete(second, before))
                require(active_notes(base) == {60},
                        "Second panic affected first instrument")
                request(base + "/notes/60?velocity=0", "POST", 202)
                wait_until(lambda: all(
                    v["phase"] == "idle"
                    for v in request(base + "/state")["voices"]))
                require(all(v["phase"] == "idle"
                            for v in request(second + "/state")["voices"]),
                        "Second instrument not idle")
                wait_until(isolated_targets)
                # The global command acts on both resources; the scoped
                # command above did not affect the other instrument.
                request(base + "/notes/61?velocity=100", "POST", 202)
                request(second + "/notes/68?velocity=100", "POST", 202)
                wait_until(lambda: active_notes(base) == {61} and
                           active_notes(second) == {68})
                a_before = request(base + "/state")["panic_batches"]
                b_before = request(second + "/state")["panic_batches"]
                request("/v1/panic", "POST", 202)
                wait_until(lambda: panic_complete(base, a_before) and
                           panic_complete(second, b_before))
                require(not request("/v1/status")["panic_pending"] and
                        isolated_targets(), "Invalid global panic state")

            # A partial peer cannot delay shutdown or dispatch a mutation
            # after an authenticated shutdown request has been accepted.
            with socket.create_connection(("127.0.0.1", port), 2) as slow:
                slow.sendall(b"POST /v1/instruments/1/panic HTTP/1.1\r\n")
                request("/v1/shutdown", "POST", 202)
                require(proc.wait(timeout=5) == 0, "Service failed at shutdown")
                slow.settimeout(2)
                require(slow.recv(1) == b"", "Incomplete peer not closed")
            output = os.pread(log.fileno(), 65536, 0).decode(errors="replace")
            require("healthy=1" in output and "nonfinite=0" in output and
                    "midi_dropped=0" in output and
                    "parameter_dropped=0" in output, "Unhealthy diagnostics")
            if not demo:
                expected_midi, expected_parameters = (8, 3) if count > 1 else (3, 2)
                expected_panic = 4 if count > 1 else 1
                require("midi_delivered={}".format(expected_midi) in output and
                        "parameter_delivered={}".format(expected_parameters) in output and
                        "panic_batches={}".format(expected_panic) in output and
                        "panic_pending=0" in output, "Unexpected event delivery")
            return port
        except Exception:
            print(os.pread(log.fileno(), 65536, 0).decode(errors="replace"),
                  file=sys.stderr)
            raise
        finally:
            if proc.poll() is None:
                proc.terminate()
                try:
                    proc.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()


if __name__ == "__main__":
    binary = sys.argv[1]
    bad_env = dict(os.environ)
    bad_env["GRAFITED_TOKEN"] = ""
    rejected = subprocess.run([binary, "--backend=null", "--listen=0"],
                              env=bad_env, capture_output=True, timeout=3)
    require(rejected.returncode != 0, "Invalid explicit token accepted")
    port = exercise(binary)
    exercise(binary, demo=True, requested_port=port)
    exercise(binary, requested_port=port, count=2)
    print("grafite_synth local HTTP PASS (restart, fair slots, isolated instruments)")
