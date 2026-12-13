"""Independent client of the generic session service (no device needed)."""

import http.client
import json
import os
from pathlib import Path
import re
import secrets
import subprocess
import sys
import tempfile
import time

import control_v2_schema


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def wait_until(predicate, timeout=5):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        value = predicate()
        if value:
            return value
        time.sleep(0.02)
    raise RuntimeError("Timed out waiting for generic session service")


def exercise(binary, example, directory):
    token = secrets.token_hex(32)
    env = dict(os.environ, GRAFITED_TOKEN=token)
    source = directory / "session.json"
    saved = directory / "saved.json"
    definition = json.loads(example.read_text(encoding="utf-8"))
    polyphonic = bool(definition.get("composites"))
    control_input = "parameters" if polyphonic else "level"
    control_key = "master_gain" if polyphonic else "gain"
    control_queue = "parameter_control" if polyphonic else "level_control"
    # Add a different graph with a different bus width and a zero-filled
    # input, proving that the server does not assume a synth topology.
    definition["graphs"].append({
        "id": "monitor", "label": "M" * 1100,
        "modules": [{"id": "gain", "type": "grafite.gain",
                     "contract_version": "1.0", "config": {"initial_gain": 0.5}}],
        "audio_inputs": [{"id": "in", "channels": 1}],
        "audio_outputs": [{"id": "out", "channels": 1}],
        "event_inputs": [{"id": "midi"}, {"id": "orphan"}],
        "event_input_connections": [
            {"source": "midi",
             "destination": "gain:parameters"}],
        "audio_input_connections": [
            {"source": "in", "destination": "gain:audio"}],
        "audio_output_connections": [
            {"source": "gain:audio", "destination": "out"}]
    })
    definition["audio_inputs"] = [
        {"id": "capture", "endpoint": "monitor:in"}]
    definition["audio_outputs"].append(
        {"id": "monitor", "endpoint": "monitor:out"})
    # A misleading port name, an unexposed parameter receiver and an
    # unconnected input must not create raw MIDI ingress.
    definition["event_inputs"].extend([
        {"id": "not_midi",
         "input": "monitor:midi", "capacity": 16},
        {"id": "unused",
         "input": "monitor:orphan", "capacity": 16}
    ])
    # A second independent MIDI-capable ingress exercises source identity
    # uniqueness without needing a connected physical device.
    monitor = definition["graphs"][-1]
    monitor["modules"].append({"id": "notes",
                              "type": "grafite.midi_note_controller",
                              "contract_version": "1.0"})
    monitor["event_inputs"].append({"id": "notes"})
    monitor["event_input_connections"].append({
        "source": "notes", "destination": "notes:midi"})
    definition["event_inputs"].append({
        "id": "other_midi",
        "input": "monitor:notes", "capacity": 16})
    source.write_text(json.dumps(definition), encoding="utf-8")
    # Reject bad ownership plans without opening any native devices.
    for options, message in [
        (["--midi-source=missing:0"], "Unknown MIDI source queue"),
        (["--midi-source=" + control_queue + ":0"], "Native MIDI requires a MIDI-only queue"),
        (["--midi-source=keyboard:0", "--midi-source=keyboard:1"], "Duplicate MIDI queue binding"),
        (["--midi-source=keyboard:bad"], "Invalid integer"),
        (["--midi-source=not_midi:0"], "Native MIDI requires a MIDI-only queue"),
        (["--midi-source=keyboard:0", "--midi-source=other_midi:0"],
         "Duplicate native MIDI source index"),
        (["--merge-midi-source=missing:0"], "Unknown MIDI source queue"),
        (["--merge-midi-source=" + control_queue + ":0"], "Merged MIDI requires MIDI capability"),
        (["--midi-source=keyboard:0", "--merge-midi-source=keyboard:1"],
         "Conflicting exclusive and merged MIDI binding"),
        (["--merge-midi-source=keyboard:0", "--merge-midi-source=other_midi:0"],
         "Duplicate native MIDI source index"),
    ]:
        failed = subprocess.run([binary, "--backend=null", "--session=" + str(source),
                                 "--seconds=1", *options], env=env,
                                capture_output=True, text=True, timeout=5)
        require(failed.returncode != 0 and message in failed.stderr,
                "Invalid source binding was not rejected: " + str(options))
    command = [binary, "--backend=null", "--session=" + str(source),
               "--save-session=" + str(saved), "--listen=0"]
    with tempfile.TemporaryFile(mode="w+b") as log:
        proc = subprocess.Popen(command, env=env, stdout=log,
                                stderr=subprocess.STDOUT)
        try:
            def ready():
                require(proc.poll() is None, "Session exited during startup")
                data = os.pread(log.fileno(), 65536, 0)
                match = re.search(rb"grafited http=127\.0\.0\.1:(\d+)", data)
                return int(match.group(1)) if match else None

            port = wait_until(ready)

            def request(path, method="GET", code=200, auth=True, payload=None):
                connection = http.client.HTTPConnection("127.0.0.1", port, timeout=3)
                try:
                    headers = {"Authorization": "Bearer " + token} if auth else {}
                    if payload is not None:
                        headers["Content-Type"] = "application/json"
                        if not isinstance(payload, (str, bytes)):
                            payload = json.dumps(payload)
                    connection.request(method, path, body=payload, headers=headers)
                    response = connection.getresponse()
                    raw = response.read(65537)
                    body = json.loads(raw)
                    if path.startswith("/v2/"):
                        require(len(raw) <= 61440, "v2 response budget exceeded")
                        control_v2_schema.response(path, method, response.status, body)
                        if method == "POST" and response.status < 300:
                            control_v2_schema.request(path, json.loads(payload))
                    require(response.status == code,
                            "{} {}: expected {}, got {} {}".format(
                                method, path, code, response.status, body))
                    return body
                finally:
                    connection.close()

            request("/v1/status", auth=False, code=401)
            request("/", auth=False, code=401)
            request("/", code=404)
            request("/synth.js", auth=False, code=401)
            request("/synth.js", code=404)
            request("/v1/instruments", code=404)
            request("/v1/panic", method="POST", code=404)
            # Preserve v1 error identifiers and validation precedence.
            def error(path, status, identifier, method="POST"):
                require(request(path, method, status) == {"error": identifier},
                        "Changed v1 error: " + path)

            error("/v1/queues/missing/midi", 404, "unknown_or_non_midi_queue")
            error("/v1/queues/keyboard/midi", 400, "missing_bytes")
            error("/v1/queues/keyboard/midi?bytes=144,69,128", 422, "invalid_midi")
            error("/v1/queues/missing/cancel", 404, "unknown_queue")
            error("/v1/queues/" + control_queue + "/cancel", 409,
                  "emergency_unsupported")
            error("/v1/graphs/missing/modules/synth/panic", 404, "unknown_graph")
            error("/v1/graphs/voice/modules/missing/panic", 404, "unknown_module")
            error("/v1/graphs/missing/modules", 404, "unknown_graph", "GET")
            error("/v1/graphs/missing/parameters", 404, "unknown_graph", "GET")
            status = request("/v1/status")
            require(status["mode"] == "session" and status["running"] and
                    status["graph_count"] == 2 and not status["global_panic"] and
                    status["target_kind"] == "requested", "Incorrect session status")
            require(status["host_mute"] == {
                "supported": True, "requested_muted": False,
                "completed_muted": False, "pending": False,
                "request_id": 0, "completed_id": 0}, "Initial mute state")
            request("/v1/mute", "POST", 401, auth=False)
            def gate():
                return request("/v1/status")["host_mute"]
            def completed(request_id, muted):
                state = gate()
                return (state["request_id"] == request_id and
                        state["completed_id"] == request_id and
                        state["requested_muted"] == muted and
                        state["completed_muted"] == muted and
                        not state["pending"])
            mute_id = request("/v1/mute", "POST", 202)["request_id"]
            wait_until(lambda: completed(mute_id, True))
            require(request("/v1/mute", "POST", 202)["request_id"] == mute_id,
                    "Repeated mute not idempotent")
            # Versioned contract on the same listener. Avoid changing
            # the v1 requested/applied baseline or emergency counters.
            request("/v2/capabilities", code=401, auth=False)
            caps = request("/v2/capabilities")
            require(caps["protocol_version"] == "1.0" and
                    caps["http_api_version"] == 2 and
                    re.fullmatch(r"[0-9a-f]{32}", caps["generation"]) and
                    caps["clock_epoch"] == "1" and
                    caps["retry"]["retained_outcomes"] == 64,
                    "Invalid v2 capabilities")
            env2 = {"protocol_version": "1.0", "generation": caps["generation"]}
            def post2(path, fields, code=200):
                return request("/v2/" + path, "POST", code, payload={**env2, **fields})
            require(post2("streams/open", {"protocol_version": "2.0"}, 409) ==
                    {"error": "unsupported_protocol_version"}, "Version negotiation")
            stale = "0" * 32 if caps["generation"] != "0" * 32 else "1" * 32
            require(post2("streams/open", {"generation": stale}, 409) ==
                    {"error": "stale_generation"}, "Stale generation accepted")
            stream = post2("streams/open", {})
            require(stream["next_sequence"] == "1", "Invalid sequence start")
            sid = stream["stream_id"]
            def submit(seq, command, code=202, **fields):
                return post2("commands", {"stream_id": sid, "sequence": seq,
                                          "command": command, **fields}, code)
            cmd = {"type": "mute", "muted": True}
            require(submit("2", cmd, 409) == {"error": "sequence_gap"}, "Gap accepted")
            require(submit("01", cmd, 400) == {"error": "malformed_command"}, "Noncanonical ID")
            require(submit(1, cmd, 400) == {"error": "malformed_command"}, "Numeric ID accepted")
            require(submit("1", dict(cmd, extra=True), 400) ==
                    {"error": "malformed_command"}, "Unknown field accepted")
            require(request("/v2/commands", "POST", 400, payload=
                            '{"sequence":"1","sequence":"2"}') ==
                    {"error": "malformed_command"}, "Duplicate member accepted")
            require(request("/v2/commands", "POST", 400, payload=b'{"x":"\xff"}') ==
                    {"error": "malformed_command"}, "Invalid UTF-8 accepted")
            first = submit("1", cmd)
            require(first["outcome"] == {"kind": "operation", "request_id": str(mute_id)}
                    and first["replayed"] is False, "Incorrect v2 operation receipt")
            again = submit("1", cmd)
            require(again == dict(first, replayed=True), "Retry changed receipt")
            require(submit("1", {"type": "mute", "muted": False}, 409) ==
                    {"error": "sequence_conflict"}, "Conflict accepted")
            bad = {"type": "parameter", "graph": "voice", "input": control_input,
                   "key": control_key, "value": 5000,
                   "schedule": {"clock_epoch": caps["clock_epoch"], "frame": None}}
            rejection = submit("2", bad, 200)
            require(rejection["outcome"] == {"kind": "rejected", "error": "parameter_out_of_range"}
                    and submit("2", bad, 200) == dict(rejection, replayed=True),
                    "Domain rejection not retained")
            # A real timed parameter command leaves the baseline unchanged.
            good = dict(bad, value=0.04)
            timed = submit("3", good)
            require(timed["outcome"]["kind"] == "queued" and
                    timed["outcome"]["clock_epoch"] == caps["clock_epoch"] and
                    int(timed["outcome"]["scheduled_frame"]) >= 0 and
                    submit("3", good) == dict(timed, replayed=True), "Timed receipt replay")
            require(post2("streams/close", {"stream_id": sid}) == {"closed": True},
                    "Stream close failed")
            require(submit("3", good, 404) == {"error": "unknown_stream"}, "Closed stream replay")
            request("/v1/mute", "POST", 400, payload={"muted": False})
            info = request("/v1/session")
            require(info["id"] == definition["id"] and
                    info["label"] == definition["label"] and
                    info["schema_version"] == definition["schema_version"] and
                    [x["channels"] for x in info["audio_outputs"]] == [2, 1] and
                    [x["channels"] for x in info["audio_inputs"]] == [1],
                    "Incorrect logical bus discovery")
            require([g["id"] for g in request("/v1/graphs")["graphs"]] ==
                    ["voice", "monitor"], "Incorrect graph discovery")
            modules = request("/v1/graphs/voice/modules")["modules"]
            supported = {m["id"] for m in modules if m["panic_supported"]}
            require(supported == ({"synth"} if polyphonic else set()),
                    "Incorrect explicit module emergency capabilities")
            request("/v1/graphs/monitor/modules/gain/panic", "POST", 409)
            request("/v1/graphs/voice/modules/missing/panic", "POST", 404)
            request("/v1/queues/" + control_queue + "/cancel", "POST", 409)
            request("/v1/queues/missing/cancel", "POST", 404)
            request("/v1/queues/keyboard/cancel", "POST", 401, auth=False)
            def emergency_complete(path, ident):
                state = request(path)
                return state if (state["completed_id"] == ident and
                                 not state["pending"]) else None
            cancel_path = "/v1/queues/keyboard/cancel"
            ident = request(cancel_path, "POST", 202)["request_id"]
            require(wait_until(lambda: emergency_complete(cancel_path, ident))["batches"] == 1,
                    "Queue cancellation acknowledgement missing")
            if polyphonic:
                panic_path = "/v1/graphs/voice/modules/synth/panic"
                request(panic_path, "POST", 401, auth=False)
                ident = request(panic_path, "POST", 202)["request_id"]
                require(wait_until(lambda: emergency_complete(panic_path, ident))["batches"] == 1,
                        "Module panic acknowledgement missing")
            # All read paths are generation-bound and schema-checked.
            def read2(path, extra="", code=200, auth=True):
                return request("/v2/" + path + "?generation=" + caps["generation"] +
                               extra, code=code, auth=auth)
            require(read2("status")["host_mute"]["completed_id"] == str(mute_id),
                    "v2 mute completion")
            require(read2("session")["id"] == definition["id"], "v2 session identity")
            require(read2("graphs", auth=False, code=401) == {"error": "unauthorized"},
                    "v2 read authentication")
            require(request("/v2/graphs", code=400) == {"error": "invalid_query"},
                    "Missing generation")
            require(request("/v2/graphs?generation=" + stale, code=409) ==
                    {"error": "stale_generation"}, "Stale read")
            for query in ("&limit=0", "&limit=65", "&offset=01", "&offset=-1",
                          "&limit=1&limit=2", "&unexpected=1", "&"):
                require(read2("graphs", query, 400) == {"error": "invalid_query"},
                        "Invalid pagination accepted: " + query)
            require(read2("graphs", "&offset=3", 400) == {"error": "invalid_offset"},
                    "Invalid offset accepted")
            require(read2("status", "&limit=1", 400) == {"error": "invalid_query"},
                    "Paging on scalar endpoint")
            require(read2("graphs/missing/modules", code=404) ==
                    {"error": "unknown_graph"}, "Unknown graph")
            require(read2("graphs/monitor/modules/gain/panic", code=409) ==
                    {"error": "emergency_unsupported"}, "Unsupported panic")
            def enumerate2(path):
                items, offset = [], 0
                total = None
                while True:
                    p = read2(path, "&limit=1&offset=" + str(offset))
                    require(p["generation"] == caps["generation"] and p["offset"] == offset,
                            "Incorrect page identity")
                    if total is None:
                        total = p["total"]
                    require(p["total"] == total and len(p["items"]) <= 1,
                            "Unstable enumeration")
                    items.extend(p["items"])
                    if p["next_offset"] is None:
                        require(len(items) == total, "Incomplete enumeration")
                        return items
                    require(p["next_offset"] == offset + len(p["items"]) and p["items"],
                            "No page progress")
                    offset = p["next_offset"]
            graphs2 = enumerate2("graphs")
            require([g["id"] for g in graphs2] == ["voice", "monitor"],
                    "Graph page order")
            require(graphs2[1]["label"] is None and graphs2[1]["label_omitted"],
                    "Oversized label not explicitly omitted")
            require(request("/v1/graphs")["graphs"][1]["label"] == "M" * 1100,
                    "Legacy label altered")
            end = read2("graphs", "&offset=2")
            require(end["items"] == [] and end["next_offset"] is None, "End page")
            require([b["direction"] for b in enumerate2("buses")] ==
                    ["input", "output", "output"], "Bus page order")
            require(enumerate2("graphs/voice/modules") == modules, "Module page order")
            require(enumerate2("graphs/monitor/parameters") == [], "Empty parameters")
            params = enumerate2("graphs/voice/parameters")
            require(any(p["key"] == control_key and p["requested"] == 0.04
                        for p in params), "v2 parameter descriptors")
            page = read2("graphs/voice/parameters")
            require(int(page["applied_sequence"]) > 0 and
                    int(page["applied_frame_end"]) > 0, "Missing publication metadata")
            require({q["id"]: q["kind"] for q in enumerate2("queues")} ==
                    {q["id"]: q["kind"] for q in request("/v1/queues")["queues"]},
                    "Queue page discovery")

            # Exercise remaining v2 command kinds and explicit scheduling.
            sid = post2("streams/open", {})["stream_id"]
            cap_now = request("/v2/capabilities")
            future = int(cap_now["clock_anchor_frame"]) + int(cap_now["sample_rate"])
            midi2 = {"type": "midi", "queue": "other_midi", "bytes": [144, 60, 100],
                     "schedule": {"clock_epoch": caps["clock_epoch"], "frame": "0"}}
            require(submit("1", midi2, 200)["outcome"]["error"] == "schedule_too_early",
                    "Strict late scheduling")
            midi2["schedule"]["frame"] = str(future)
            accepted = submit("2", midi2)
            require(accepted["outcome"]["scheduled_frame"] == str(future) and
                    accepted["outcome"]["adjustment_frames"] == "0" and
                    submit("2", midi2) == dict(accepted, replayed=True),
                    "Explicit frame receipt")
            cancel2 = {"type": "cancel", "queue": "other_midi"}
            c2 = submit("3", cancel2)
            require(submit("3", cancel2) == dict(c2, replayed=True), "Cancel replay")
            wait_until(lambda: read2("queues/other_midi/cancel")["completed_id"] ==
                       c2["outcome"]["request_id"])
            panic2 = {"type": "panic", "graph": "voice" if polyphonic else "monitor",
                      "module": "synth" if polyphonic else "gain"}
            p2 = submit("4", panic2, 202 if polyphonic else 200)
            require(submit("4", panic2, 202 if polyphonic else 200) ==
                    dict(p2, replayed=True), "Panic replay")
            if polyphonic:
                wait_until(lambda: read2("graphs/voice/modules/synth/panic")["completed_id"]
                           == p2["outcome"]["request_id"])
            else:
                require(p2["outcome"]["error"] == "emergency_unsupported",
                        "Unsupported panic receipt")
            post2("streams/close", {"stream_id": sid})
            discovery = request("/v1/queues")["queues"]
            queues = {q["id"]: q["kind"] for q in discovery}
            expected_queues = {"keyboard": "raw_midi", control_queue: "parameter",
                               "not_midi": "unclassified", "unused": "unclassified",
                               "other_midi": "raw_midi"}
            if not polyphonic:
                expected_queues["envelope_control"] = "parameter"
            require(queues == expected_queues, "Incorrect queues")
            for queue in discovery:
                kind = expected_queues[queue["id"]]
                require(queue["capabilities"] == {
                    "midi": kind == "raw_midi", "parameter": kind == "parameter"},
                    "Incorrect explicit queue capabilities")
                require(queue["source"] == {
                    "kind": "none" if kind == "unclassified" else "service"},
                    "Incorrect queue source ownership")
                require(queue["midi_writable"] == (kind == "raw_midi"),
                        "Incorrect MIDI write availability")
                require(queue["cancel_supported"] == (kind == "raw_midi"),
                        "Incorrect queue cancellation capability")
            for name in ("not_midi", "unused"):
                request("/v1/queues/" + name + "/midi?bytes=144,69,100",
                        "POST", 404)
            request("/v1/graphs/monitor/parameters/midi/gain?value=0.1",
                    "POST", 404)
            base = "/v1/graphs/voice/parameters"
            route = base + "/" + control_input + "/" + control_key
            def gain():
                data = request(base)
                require(data["target_kind"] == "requested", "Wrong target semantics")
                return next(x for x in data["parameters"]
                            if x["input"] == control_input and x["key"] == control_key)
            require(gain()["requested"] == 0.04 and gain()["writable"],
                    "Initial requested value missing")
            def applied_gain(expected):
                data = request(base)
                value = next(x for x in data["parameters"]
                             if x["input"] == control_input and x["key"] == control_key)
                if data["applied_sequence"] == 0:
                    require(data["applied_frame_end"] is None and
                            value["applied"] is None, "Premature applied state")
                    return None
                require(data["applied_frame_end"] > 0, "Invalid snapshot frame")
                return data if value["applied"] == expected else None
            initial_applied = wait_until(lambda: applied_gain(0.04))
            request(base, code=401, auth=False)
            require(request("/v1/graphs/monitor/parameters")["parameters"] == [],
                    "Unexpected monitor parameters")
            client = example.with_name("sessionctl.py")
            result = subprocess.run(
                [sys.executable, str(client), "--port", str(port),
                 "set", "voice", control_input, control_key, "0.125"],
                env=env, capture_output=True, timeout=5)
            require(result.returncode == 0 and
                    json.loads(result.stdout)["queued"],
                    "Independent sessionctl failed: " + repr(result.stderr))
            require(gain()["requested"] == 0.125, "Requested target missing")
            updated = wait_until(lambda: applied_gain(0.125))
            require(updated["applied_sequence"] > initial_applied["applied_sequence"] and
                    updated["applied_frame_end"] > initial_applied["applied_frame_end"],
                    "Applied target was not a later DSP snapshot")
            request(route + "?value=5", "POST", 422)
            request(route + "?value=nan", "POST", 400)
            request(base + "/" + control_input + "/unknown?value=1", "POST", 404)
            request(route + "?value=0.25", "POST", 401, auth=False)
            require(gain()["requested"] == 0.125, "Rejected command changed target")
            midi = "/v1/queues/keyboard/midi?bytes="
            request(midi + "144,69,100", "POST", 202)
            if polyphonic:
                request(midi + "144,72,100", "POST", 202)
            # Give the attack time to produce nonzero audio before release.
            note_frame = wait_until(lambda: request("/v1/status")["frame"])
            wait_until(lambda: (request("/v1/status")["frame"] or 0) >=
                       note_frame + 8 * status["max_block"])
            require(completed(mute_id, True), "MIDI changed host mute")
            mute_id = request("/v1/unmute", "POST", 202)["request_id"]
            wait_until(lambda: completed(mute_id, False))
            request(midi + "144,69,128", "POST", 422)
            request(midi + "144,69", "POST", 422)
            request("/v1/queues/" + control_queue + "/midi?bytes=144,69,100",
                    "POST", 404)
            request(midi + "128,69,0", "POST", 202)
            if polyphonic:
                request(midi + "128,72,0", "POST", 202)

            # Wait for the DSP timeline, not a guessed sleep. The lead is
            # three blocks; a substantially larger margin covers arrival.
            def frame():
                return request("/v1/status")["frame"]
            start = wait_until(frame)
            wait_until(lambda: (frame() or 0) >= start + 8 * status["max_block"])
            request("/v1/shutdown", "POST", 202)
            require(proc.wait(timeout=5) == 0, "Generic service failed")
            output = os.pread(log.fileno(), 65536, 0).decode()
            require("healthy=1" in output and "events_dropped=0" in output and
                    "grafited session saved" in output, output)
            peak = re.search(r"\bpeak=([^ ]+)", output)
            require(peak and 0 < float(peak.group(1)) <= 0.1251,
                    "No valid rendered audio: " + output)
            state = json.loads(saved.read_text(encoding="utf-8"))
            gain_state = [p for p in state["parameter_state"]
                          if p["graph"] == "voice" and p["input"] == control_input and
                          p["parameter"] == control_key]
            require(len(gain_state) == 1 and gain_state[0]["value"] == 0.125,
                    "Saved state did not capture applied target")
            def buses(document):
                return [(b["id"], b["endpoint"])
                        for b in document["audio_outputs"]]
            require(buses(state) == buses(definition), "Bus order changed on save")
            if polyphonic:
                # The writer may omit empty labels/arrays; compare the
                # typed identity and voice topology rather than raw bytes.
                require(len(state["composites"]) == 1 and
                        state["composites"][0]["type"] == "local.poly_synth" and
                        state["composites"][0]["polyphony"] ==
                        definition["composites"][0]["polyphony"] and
                        state["composites"][0]["graph"]["modules"] ==
                        definition["composites"][0]["graph"]["modules"],
                        "Voice template changed on save")
        finally:
            if proc.poll() is None:
                proc.terminate()
                try:
                    proc.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()

    previous = saved.read_bytes()
    # Reload and process saved topology without HTTP or synth flags.
    result = subprocess.run([binary, "--backend=null", "--session=" + str(saved),
                             "--seconds=1"], capture_output=True, timeout=6)
    require(result.returncode == 0 and b"healthy=1" in result.stdout,
            "Saved session could not be reloaded")

    def rejected(args, expected):
        result = subprocess.run(args, capture_output=True, timeout=6, env=env)
        require(result.returncode != 0 and expected in result.stderr,
                "Invalid session accepted: " + repr(result.stderr))
        require(saved.read_bytes() == previous, "Rejected session changed saved file")

    rejected([binary, "--backend=null", "--session=" + str(source), "--demo"],
             b"Unknown or incomplete option")
    rejected([binary, "--backend=null", "--save-session=" + str(saved)],
             b"--session is required")
    definition["processing"]["max_block_size"] = 1000000000
    source.write_text(json.dumps(definition), encoding="utf-8")
    rejected(command, b"operating limits")
    source.write_text("{", encoding="utf-8")
    rejected(command, b"JSON byte")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as temporary:
        exercise(sys.argv[1], Path(sys.argv[2]), Path(temporary))
    print("grafited generic session PASS")
