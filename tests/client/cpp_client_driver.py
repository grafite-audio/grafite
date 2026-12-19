"""Drive the compiled C++ client with a scripted peer or real daemon."""
import json
import os
from pathlib import Path
import re
import socket
import subprocess
import sys
import tempfile
import time

GEN = "a" * 32
TOKEN = "b" * 64
CAPS = {
    "generation": GEN, "protocol_version": "1.0", "http_api_version": 2,
    "clock_epoch": "1", "lead_frames": "1536", "horizon_frames": "96000",
    "max_block": "512", "sample_rate": 48000, "clock_anchor_frame": "0",
    "retry": {"active_streams": 32, "retained_outcomes": 64,
              "max_key_bytes": 128, "idle_timeout_ns": "120000000000"},
    "max_body_bytes": 8192, "max_response_body_bytes": 61440,
    "default_page_size": 16, "max_page_size": 64, "metadata_bytes": 1024,
    "command_types": ["parameter", "midi", "mute", "panic", "cancel"],
    "scheduling": ["arrival", "absolute_frame"], "state_polling": True,
    "sequenced_retry": True, "graceful_shutdown": True,
}


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def encoded(value, status=200):
    body = json.dumps(value, separators=(",", ":")).encode("utf-8")
    return ("HTTP/1.1 {} OK\r\nContent-Type: application/json\r\n"
            "Connection: close\r\nContent-Length: {}\r\n\r\n".format(
                status, len(body))).encode("ascii") + body


def receipt(seq, outcome, status=202, replayed=False):
    return encoded({"generation": GEN, "stream_id": "1", "sequence": str(seq),
                    "replayed": replayed, "outcome": outcome}, status)


def read(peer, port):
    data = b""
    while b"\r\n\r\n" not in data:
        chunk = peer.recv(4096)
        require(chunk, "incomplete request")
        data += chunk
        require(len(data) <= 16384, "oversized request")
    head, body = data.split(b"\r\n\r\n", 1)
    lines = head.decode("ascii").split("\r\n")
    method, path, version = lines[0].split(" ")
    headers = dict(line.split(": ", 1) for line in lines[1:])
    require(version == "HTTP/1.1" and headers["Host"] == "127.0.0.1:" + str(port)
            and headers["Authorization"] == "Bearer " + TOKEN, "request headers")
    length = int(headers.get("Content-Length", "0"))
    while len(body) < length:
        chunk = peer.recv(4096)
        require(chunk, "truncated body")
        body += chunk
    require(len(body) == length, "request length")
    if body:
        require(method == "POST" and headers["Content-Type"] == "application/json",
                "request content type")
        value = json.loads(body)
        require(value["generation"] == GEN and value["protocol_version"] == "1.0",
                "request identity")
    return method, path, body


def scripted(binary, mode, responses):
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as listener:
        listener.bind(("127.0.0.1", 0))
        listener.listen(1)
        listener.settimeout(4)
        port = listener.getsockname()[1]
        proc = subprocess.Popen([binary, mode, str(port)],
                                env=dict(os.environ, GRAFITED_TOKEN=TOKEN))
        seen = []
        try:
            for path, response in responses:
                with listener.accept()[0] as peer:
                    peer.settimeout(2)
                    method, actual, body = read(peer, port)
                    require(actual == path and method == (
                        "GET" if path == "/v2/capabilities" or
                        path.startswith("/v2/graphs/") else "POST"), "request route")
                    seen.append(body)
                    if mode == "deadline":
                        time.sleep(0.3)
                    elif response is not None:
                        # Split the status/header from the rest.
                        try:
                            peer.sendall(response[:12])
                            peer.sendall(response[12:])
                        except (BrokenPipeError, ConnectionResetError):
                            if mode != "framing":
                                raise
            require(proc.wait(timeout=5) == 0, "C++ client failed: " + mode)
            return seen
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()


def fake_tests(binary):
    cap = ("/v2/capabilities", encoded(CAPS))
    parameter_path = ("/v2/graphs/voice/parameters?generation=" + GEN +
                      "&offset=0&limit=16")
    legacy = {"input": "control", "key": "gain", "label": "Gain",
              "unit": "", "label_omitted": False, "unit_omitted": False,
              "minimum": -2, "maximum": 5, "default": 0,
              "requested": 5, "applied": 0, "writable": True}
    choices = [{"value": -2, "key": "negative"}, {"value": 0, "key": "off"},
               {"value": 5, "key": "high"}]
    discrete = dict(legacy, key="mode", choices=choices)

    def page(item):
        return encoded({"generation": GEN, "offset": 0, "total": 2,
                        "items": [legacy, item], "next_offset": None,
                        "applied_sequence": "1", "applied_frame_end": "8"})

    scripted(binary, "choices", [
        cap, (parameter_path, page(discrete)),
        (parameter_path, page(dict(discrete, requested=1))),
        (parameter_path, page(dict(discrete, choices=list(reversed(choices))))),
    ])
    registration = ("/v2/streams/open", encoded(
        {"generation": GEN, "stream_id": "1", "next_sequence": "1"}))
    close = ("/v2/streams/close", encoded({"closed": True}))
    command = "/v2/commands"
    seen = scripted(binary, "retry", [
        cap, registration, (command, None),
        (command, receipt(1, {"kind": "operation", "request_id": "7"}, replayed=True)),
        (command, receipt(2, {"kind": "rejected", "error": "parameter_out_of_range"}, 200)),
        (command, receipt(3, {"kind": "queued", "clock_epoch": "1",
                             "scheduled_frame": "18446744073709551615",
                             "adjustment_frames": "0"})), close,
    ])
    require(seen[2] == seen[3] and json.loads(seen[2])["sequence"] == "1", "retry bytes")
    require(json.loads(seen[4])["sequence"] == "2" and
            json.loads(seen[5])["command"]["schedule"]["frame"] ==
            "18446744073709551615", "sequence/precision")
    seen = scripted(binary, "expired", [cap, registration, (command, None),
                    (command, encoded({"error": "unknown_stream"}, 404))])
    require(seen[2] == seen[3], "expired retry bytes")
    seen = scripted(binary, "contradictory", [
        cap, registration,
        (command, receipt(1, {"kind": "queued", "clock_epoch": "1",
                             "scheduled_frame": "1", "adjustment_frames": "0"})),
        (command, receipt(1, {"kind": "indeterminate",
                             "error": "admission_indeterminate"}, 200, True)), close,
    ])
    require(seen[2] == seen[3], "contradictory retry bytes")
    for bad in (
        encoded(CAPS).replace(b"Content-Length:", b"Content-Length: 1\r\nContent-Length:"),
        encoded(CAPS).replace(b"Connection: close", b"Transfer-Encoding: chunked\r\nConnection: close"),
        encoded(CAPS).replace(b'"generation":', b'"generation":"duplicate","generation":'),
        b"HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\n"
        b"Content-Length: 61441\r\n\r\n",
    ):
        scripted(binary, "framing", [("/v2/capabilities", bad)])
    scripted(binary, "truncated", [("/v2/capabilities", encoded(CAPS)[:-3])])
    scripted(binary, "deadline", [("/v2/capabilities", None)])
    discovery_tests(binary)


def discovery_tests(binary):
    import fcntl
    with tempfile.TemporaryDirectory() as root:
        path = Path(root) / "runtime"
        env = dict(os.environ, GRAFITE_RUNTIME_DIR=str(path))
        env.pop("GRAFITED_TOKEN", None)

        def run(mode, environment=env):
            result = subprocess.run([binary, mode, "0"], env=environment, timeout=5)
            require(result.returncode == 0, "discovery test failed: " + mode)

        run("discover-empty")
        path.mkdir(mode=0o700)
        files = []
        for digit, port in (("a", 8765), ("b", 8766)):
            name = path / ("grafited-" + digit * 32 + ".json")
            name.write_text(json.dumps({"version": 1, "service": "grafited",
                                         "instance": digit * 32, "pid": 42,
                                         "port": port, "token": TOKEN}), encoding="utf-8")
            name.chmod(0o600)
            files.append(name)
        run("discover-empty")
        with files[0].open("rb") as first, files[1].open("rb") as second:
            fcntl.flock(first, fcntl.LOCK_EX | fcntl.LOCK_NB)
            fcntl.flock(second, fcntl.LOCK_EX | fcntl.LOCK_NB)
            run("discover-ambiguous")
        files[0].chmod(0o644)
        run("discover-invalid")
        files[0].unlink()
        files[0].symlink_to(files[1])
        run("discover-invalid")
        files[0].unlink()
        alias = Path(root) / "alias"
        alias.symlink_to(path, target_is_directory=True)
        run("discover-invalid", dict(env, GRAFITE_RUNTIME_DIR=str(alias)))
        path.chmod(0o755)
        run("discover-invalid")


def live_test(binary, daemon, fixture):
    with tempfile.TemporaryDirectory() as root, tempfile.TemporaryFile() as log:
        env = dict(os.environ, GRAFITE_RUNTIME_DIR=str(Path(root) / "runtime"))
        env.pop("GRAFITED_TOKEN", None)
        proc = subprocess.Popen(
            [daemon, "--backend=null", "--session=" + fixture, "--listen=0"],
            env=env, stdout=log, stderr=subprocess.STDOUT)
        try:
            deadline = time.monotonic() + 5
            while time.monotonic() < deadline:
                require(proc.poll() is None, "daemon exited")
                m = re.search(rb"grafited http=127\.0\.0\.1:(\d+)",
                              os.pread(log.fileno(), 65536, 0))
                if m:
                    port = m.group(1).decode("ascii")
                    break
                time.sleep(0.02)
            else:
                raise RuntimeError("daemon startup timeout")
            result = subprocess.run([binary, "discover-live", port], env=env, timeout=15)
            require(result.returncode == 0 and proc.wait(timeout=5) == 0, "live test failed")
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()


if __name__ == "__main__":
    if len(sys.argv) == 2:
        fake_tests(sys.argv[1])
    else:
        live_test(*sys.argv[1:4])
