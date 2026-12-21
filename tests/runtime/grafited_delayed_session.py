"""Device-free declarative delayed routing through the daemon CLI."""

import copy
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def exercise(binary, fixture, directory):
    definition = json.loads(fixture.read_text(encoding="utf-8"))
    source = directory / "session.json"
    saved = directory / "saved.json"

    def run(document, expected=None):
        source.write_text(json.dumps(document), encoding="utf-8")
        args = [
            binary, "--backend=null", "--no-listen", "--no-midi", "--seconds=1",
            "--session=" + str(source), "--save-session=" + str(saved),
        ]
        result = subprocess.run(args, capture_output=True, timeout=6)
        if expected is None:
            require(result.returncode == 0 and b"healthy=1" in result.stdout,
                    repr((result.stdout, result.stderr)))
        else:
            require(result.returncode != 0 and expected in result.stderr,
                    "Invalid session accepted: " + repr(result.stderr))

    run(definition)
    restored = json.loads(saved.read_text(encoding="utf-8"))
    require(restored["delayed_audio_connections"] ==
            definition["delayed_audio_connections"], "Saved delay topology changed")
    require(restored["graphs"] == definition["graphs"], "Graph declarations changed")
    require(restored["audio_inputs"] == definition["audio_inputs"] and
            restored["audio_outputs"] == definition["audio_outputs"],
            "Logical audio buses changed")
    require("audio_connections" not in restored, "Implicit immediate edge added")
    require(restored["parameter_state"] == [
        {"graph": "source", "input": "control", "parameter": "gain", "value": 0.5}
    ], "Applied state changed")

    run(restored)
    previous = saved.read_bytes()
    require(json.loads(previous) == restored, "Reload changed saved definition")

    cases = []
    for frames, diagnostic in [(0, b"maximum block"),
                               (63, b"maximum block"),
                               (1048576, b"storage budget")]:
        candidate = copy.deepcopy(definition)
        candidate["delayed_audio_connections"][0]["delay_frames"] = frames
        cases.append((candidate, diagnostic))
    candidate = copy.deepcopy(definition)
    candidate["audio_inputs"].append({"id": "conflict", "endpoint": "sink:in"})
    cases.append((candidate, b"routed"))
    candidate = copy.deepcopy(definition)
    candidate["delayed_audio_connections"] *= 257
    cases.append((candidate, b"topology limits"))
    # The preexisting daemon limit applies to the combined edge count.
    candidate = copy.deepcopy(definition)
    candidate["audio_connections"] = [
        {"source": "source:out", "destination": "sink:in"}
    ] * 256
    cases.append((candidate, b"topology limits"))
    for candidate, diagnostic in cases:
        run(candidate, diagnostic)
        require(saved.read_bytes() == previous, "Rejected session changed saved file")

    print("grafited declarative delayed session save/reload PASS")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as temporary:
        exercise(sys.argv[1], Path(sys.argv[2]), Path(temporary))
