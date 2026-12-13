"""Integration of automatic local credentials and discovery on POSIX."""

import http.client
import json
import os
from pathlib import Path
import stat
import subprocess
import sys
import tempfile
import time


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def wait_until(predicate):
    end = time.monotonic() + 5
    while time.monotonic() < end:
        value = predicate()
        if value:
            return value
        time.sleep(0.02)
    raise RuntimeError("Discovery startup timed out")


def exercise(binary, service, example, client, root):
    runtime = root / "runtime"
    env = dict(os.environ, GRAFITE_RUNTIME_DIR=str(runtime))
    env.pop("GRAFITED_TOKEN", None)
    config = root / "host.json"
    config.write_text(json.dumps({"format": "grafite.host", "version": 1,
                                  "backend": "null", "listen": 0,
                                  "output_protection": True}), encoding="utf-8")
    command = [binary, "--host=" + str(config)]
    if service == "grafited":
        command.append("--session=" + str(example))
    status_path = "/v2/capabilities" if service == "grafited" else "/v1/status"
    processes = []
    logs = []

    def cli(*args, expected=0, environment=env):
        result = subprocess.run([sys.executable, str(client), "--service", service,
                                 *args], env=environment, capture_output=True,
                                text=True, timeout=5)
        require(result.returncode == expected, "Unexpected discovery client result")
        return json.loads(result.stdout) if expected == 0 else None

    def start():
        log = tempfile.TemporaryFile(mode="w+b")
        logs.append(log)
        proc = subprocess.Popen(command, env=env, stdout=log,
                                stderr=subprocess.STDOUT)
        processes.append(proc)
        def ready():
            require(proc.poll() is None, "Service exited during startup")
            return b" http=127.0.0.1:" in os.pread(log.fileno(), 65536, 0)
        wait_until(ready)
        return proc, log

    def check_rejected(environment):
        result = subprocess.run(command, env=environment,
                                capture_output=True, timeout=5)
        require(result.returncode != 0, "Unsafe runtime path accepted")

    try:
        first, log = start()
        records = cli("instances")
        require(len(records) == 1 and records[0]["pid"] == first.pid,
                "Incorrect instance discovery")
        one = records[0]
        require("token" not in one, "Discovery listing leaked token")
        path = runtime / (service + "-" + one["instance"] + ".json")
        secret = json.loads(path.read_text(encoding="utf-8"))["token"]
        require(stat.S_IMODE(runtime.stat().st_mode) == 0o700 and
                stat.S_IMODE(path.stat().st_mode) == 0o600 and
                len(secret) == 64, "Incorrect discovery permissions or token")
        require(secret.encode() not in os.pread(log.fileno(), 65536, 0),
                "Token leaked in service output")
        require(cli("status")["running"], "Automatic authentication failed")
        conn = http.client.HTTPConnection("127.0.0.1", one["port"], timeout=3)
        try:
            conn.request("GET", status_path)
            require(conn.getresponse().status == 401, "Unauthenticated access")
        finally:
            conn.close()

        second, _ = start()
        records = cli("instances")
        require(len(records) == 2, "Multiple instances not discovered")
        two = next(item for item in records if item["pid"] == second.pid)
        other = runtime / (service + "-" + two["instance"] + ".json")
        require(json.loads(other.read_text(encoding="utf-8"))["token"] != secret,
                "Instance credentials reused")
        conn = http.client.HTTPConnection("127.0.0.1", two["port"], timeout=3)
        try:
            conn.request("GET", status_path,
                         headers={"Authorization": "Bearer " + secret})
            require(conn.getresponse().status == 401,
                    "Credential accepted by another instance")
        finally:
            conn.close()
        cli("status", expected=1)
        require(cli("--instance", one["instance"], "status")["running"],
                "Explicit instance selection failed")
        cli("--port", str(two["port"]), "shutdown")
        require(second.wait(timeout=5) == 0 and not other.exists(),
                "Graceful shutdown left discovery file")
        # A forced crash leaves the inode, but its liveness lock is gone.
        first.kill()
        first.wait(timeout=5)
        require(path.exists() and cli("instances") == [],
                "Abandoned descriptor considered live")
        cli("status", expected=1)

        third, _ = start()
        records = cli("instances")
        require(len(records) == 1 and records[0]["pid"] == third.pid,
                "Stale descriptor obstructed restart")
        cli("shutdown")
        require(third.wait(timeout=5) == 0 and cli("instances") == [],
                "Restart shutdown failed")

        bad = root / "unsafe"
        bad.mkdir(mode=0o755)
        bad.chmod(0o755)
        check_rejected(dict(env, GRAFITE_RUNTIME_DIR=str(bad)))
        alias = root / "alias"
        alias.symlink_to(runtime, target_is_directory=True)
        check_rejected(dict(env, GRAFITE_RUNTIME_DIR=str(alias)))
        cli("instances", expected=1, environment=dict(env, GRAFITE_RUNTIME_DIR=str(alias)))
        fake = runtime / (service + "-" + "0" * 32 + ".json")
        fake.symlink_to(path)
        cli("instances", expected=1)
        fake.unlink()
        # Reject insecure files before testing their liveness.
        fake.write_text("{}", encoding="utf-8")
        fake.chmod(0o644)
        cli("instances", expected=1)
        fake.unlink()
        # Common configuration is read before CLI options regardless of
        # argument order, with explicit disabling of listening.
        overridden = subprocess.run(command + ["--no-listen", "--seconds=1"],
                                    env=env, capture_output=True, timeout=5)
        require(overridden.returncode == 0 and b" http=127.0.0.1:" not in overridden.stdout,
                "CLI listener override failed")
        for extra in ({"token": "not-allowed"}, {"version": 2},
                      {"period_frames": 256}, {"backend": "unknown"}):
            invalid = root / "invalid.json"
            data = {"format": "grafite.host", "version": 1, "backend": "null"}
            data.update(extra)
            invalid.write_text(json.dumps(data), encoding="utf-8")
            bad_command = [binary, "--host=" + str(invalid), "--seconds=1"]
            if service == "grafited":
                bad_command.append("--session=" + str(example))
            rejected = subprocess.run(bad_command, env=env, capture_output=True, timeout=5)
            require(rejected.returncode != 0, "Invalid host configuration accepted")
        # The configured source is deliberately unavailable. Explicit
        # --no-midi must clear it before any native enumeration/launch.
        override = root / "midi-override.json"
        data = {"format": "grafite.host", "version": 1, "backend": "null"}
        source = {"name": "unavailable-regression-source"}
        if service == "grafited":
            data["midi_bindings"] = [{"queue": "keyboard", "mode": "merged",
                                      "source": source}]
        else:
            data["midi"] = source
        override.write_text(json.dumps(data), encoding="utf-8")
        args = [binary, "--no-midi", "--host=" + str(override), "--seconds=1"]
        if service == "grafited":
            args.append("--session=" + str(example))
        result = subprocess.run(args, env=env, capture_output=True, timeout=5)
        require(result.returncode == 0, "CLI MIDI disable override failed")
        # Explicit invalid tokens must not fall through to automatic mode.
        check_rejected(dict(env, GRAFITED_TOKEN=""))
        # Explicit valid legacy token does not publish credentials.
        manual = dict(env, GRAFITED_TOKEN="a" * 64)
        result = subprocess.run(command + ["--seconds=1"], env=manual,
                                capture_output=True, timeout=5)
        require(result.returncode == 0 and cli("instances") == [] and
                list(runtime.glob(service + "-*.json")) == [path],
                "Explicit mode published a descriptor")
    finally:
        for proc in processes:
            if proc.poll() is None:
                proc.kill()
                proc.wait(timeout=5)
        for log in logs:
            log.close()


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as temporary:
        exercise(sys.argv[1], sys.argv[2], Path(sys.argv[3]),
                 Path(sys.argv[4]), Path(temporary))
    print("Local discovery PASS")
