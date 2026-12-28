"""Exercise the shipped polyphonic session using the public SDK and null daemon."""

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def wait(predicate, label):
    deadline = time.monotonic() + 10
    while time.monotonic() < deadline:
        result = predicate()
        if result:
            return result
        time.sleep(0.02)
    raise RuntimeError(f"Timed out: {label}")


def run(binary, source, saved, env, change, expected):
    from grafite_client import Client, Midi, Parameter, Queued, discover

    with tempfile.TemporaryFile() as log:
        process = subprocess.Popen([
            binary, "--backend=null", "--no-midi", "--listen=0",
            f"--session={source}", f"--save-session={saved}",
        ], env=env, stdout=log, stderr=subprocess.STDOUT)
        try:
            def instance():
                require(process.poll() is None, "Daemon exited during startup")
                return next((d for d in discover() if d.pid == process.pid), None)

            found = wait(instance, "private local discovery")
            client = Client.connect_local(instance=found.instance)
            require(client.session().id == "subtractive_poly", "Wrong session")
            require({q.id for page in client.queues() for q in page.items} ==
                    {"keyboard", "parameter_control"}, "Unexpected ingress queues")

            def descriptors():
                result = {p.key: p for page in client.parameters("voice", limit=16)
                          for p in page.items}
                require(len(result) == 47, "Missing or ambiguous public parameters")
                require("level1.gain" in result and "level2.gain" in result and
                        "amp_env.attack" in result and "filter_env.attack" in result and
                        "master_gain" in result, "Qualified key discovery")
                return result

            if change:
                before = descriptors()
                require(before["level1.gain"].requested != expected["level1.gain"],
                        "Test did not change the level")
                stream = client.open_stream()
                try:
                    for key, value in expected.items():
                        receipt = stream.submit(Parameter("voice", "parameters", key,
                                                          value, client.arrival()))
                        require(isinstance(receipt.outcome, Queued), f"Rejected {key}")
                    for note in (60, 64, 67):
                        receipt = stream.submit(Midi("keyboard", (0x90, note, 100),
                                                     client.arrival()))
                        require(isinstance(receipt.outcome, Queued), "Note admission")
                    for note in (60, 64, 67):
                        receipt = stream.submit(Midi("keyboard", (0x80, note, 0),
                                                     client.arrival()))
                        require(isinstance(receipt.outcome, Queued), "Release admission")
                finally:
                    stream.close()

            def confirmed():
                values = descriptors()
                return all(values[key].requested == value and
                           values[key].applied == value for key, value in expected.items())

            wait(confirmed, "requested and applied qualified targets")
            client.shutdown()
            require(process.wait(timeout=10) == 0, "Daemon failed on shutdown")
        except Exception as error:
            log.seek(0)
            raise RuntimeError(log.read().decode(errors="replace")) from error
        finally:
            if process.poll() is None:
                process.kill()
                process.wait(timeout=5)


def main():
    binary, source = sys.argv[1:3]
    sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))
    expected = {"level1.gain": 0.375, "level2.gain": 0.625,
                "filter_env.attack": 0.03125, "amp_env.attack": 0.0625,
                "filter.cutoff": 1234.0, "master_gain": 0.125}
    with tempfile.TemporaryDirectory() as root:
        directory = Path(root)
        os.environ["GRAFITE_RUNTIME_DIR"] = str(directory / "runtime")
        os.environ.pop("GRAFITED_TOKEN", None)
        env = dict(os.environ)
        saved, second = directory / "saved.json", directory / "second.json"
        run(binary, source, saved, env, True, expected)
        first = json.loads(saved.read_text(encoding="utf-8"))
        require(first["composites"][0]["polyphony"]["parameter_keys"] == "qualified",
                "Name mode not saved")
        targets = {p["parameter"]: p["value"] for p in first["parameter_state"]}
        require(len(targets) == 47 and all(targets[k] == v for k, v in expected.items()),
                "Saved parameter state changed")
        run(binary, saved, second, env, False, expected)
        require(json.loads(second.read_text(encoding="utf-8")) == first,
                "Save/reload changed declared session or applied targets")
    print("Polyphonic subtractive SDK and daemon save/reload PASS")


if __name__ == "__main__":
    main()
