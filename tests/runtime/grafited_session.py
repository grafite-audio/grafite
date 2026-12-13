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

            request("/v2/capabilities", code=401, auth=False)
            request("/", auth=False, code=401)
            request("/", code=404)
            request("/synth.js", auth=False, code=401)
            request("/synth.js", code=404)
            # Retired routes must not perform mutations or stop the daemon.
            for path, method in (
                ("/v1/status", "GET"), ("/v1/session", "GET"),
                ("/v1/graphs", "GET"), ("/v1/queues", "GET"),
                ("/v1/instruments", "GET"), ("/v1/panic", "POST"),
                ("/v1/mute", "POST"), ("/v1/unmute", "POST"),
                ("/v1/shutdown", "POST"),
                ("/v1/queues/keyboard/midi?bytes=144,69,100", "POST"),
                ("/v1/graphs/voice/parameters/" + control_input + "/" +
                 control_key + "?value=0.1", "POST"),
                ("/v1/queues/keyboard/cancel", "POST"),
                ("/v1/graphs/voice/modules/synth/panic", "POST"),
            ):
                require(request(path, method, 404) == {"error": "unknown_endpoint"},
                        "Legacy route still available: " + path)
            caps = request("/v2/capabilities")
            require(caps["protocol_version"] == "1.0" and
                    caps["http_api_version"] == 2 and
                    re.fullmatch(r"[0-9a-f]{32}", caps["generation"]) and
                    caps["clock_epoch"] == "1" and caps["graceful_shutdown"] and
                    caps["retry"]["retained_outcomes"] == 64,
                    "Invalid v2 capabilities")
            env2 = {"protocol_version": "1.0", "generation": caps["generation"]}
            stale = "0" * 32 if caps["generation"] != "0" * 32 else "1" * 32

            def post2(path, fields, code=200, auth=True):
                return request("/v2/" + path, "POST", code, auth,
                               {**env2, **fields})

            def read2(path, extra="", code=200, auth=True):
                return request("/v2/" + path + "?generation=" + caps["generation"] +
                               extra, code=code, auth=auth)

            def error(path, identifier, code, method="GET", payload=None):
                require(request(path, method, code, payload=payload) ==
                        {"error": identifier}, "Incorrect error: " + path)

            require(post2("streams/open", {"protocol_version": "2.0"}, 409) ==
                    {"error": "unsupported_protocol_version"}, "Version negotiation")
            require(post2("streams/open", {"generation": stale}, 409) ==
                    {"error": "stale_generation"}, "Stale generation accepted")
            require(post2("shutdown", {"generation": stale}, 409) ==
                    {"error": "stale_generation"}, "Stale shutdown accepted")
            require(post2("shutdown", {}, 401, auth=False) ==
                    {"error": "unauthorized"}, "Unauthenticated shutdown")
            require(post2("shutdown", {"extra": True}, 400) ==
                    {"error": "malformed_command"}, "Malformed shutdown accepted")
            error("/v2/shutdown", "method_not_allowed", 405)
            error("/v2/status?generation=" + caps["generation"],
                  "method_not_allowed", 405, "POST")
            status = read2("status")
            require(status["mode"] == "session" and status["running"] and
                    status["backend"] == "null" and status["graph_count"] == 2 and
                    len(status["http"]) == 6, "Incorrect session status")
            require(status["host_mute"] == {
                "requested_muted": False, "completed_muted": False,
                "pending": False, "request_id": "0", "completed_id": "0"},
                "Initial mute state")
            def completed(request_id, muted):
                state = read2("status")["host_mute"]
                return (state["request_id"] == request_id and
                        state["completed_id"] == request_id and
                        state["requested_muted"] == muted and
                        state["completed_muted"] == muted and not state["pending"])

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
            mute_id = first["outcome"]["request_id"]
            require(first["outcome"]["kind"] == "operation" and
                    first["replayed"] is False, "Incorrect operation receipt")
            wait_until(lambda: completed(mute_id, True))
            require(submit("1", cmd) == dict(first, replayed=True), "Retry changed receipt")
            require(submit("1", {"type": "mute", "muted": False}, 409) ==
                    {"error": "sequence_conflict"}, "Conflict accepted")
            require(submit("2", cmd)["outcome"]["request_id"] == mute_id,
                    "Repeated target not idempotent")
            bad = {"type": "parameter", "graph": "voice", "input": control_input,
                   "key": control_key, "value": 5000,
                   "schedule": {"clock_epoch": caps["clock_epoch"], "frame": None}}
            rejection = submit("3", bad, 200)
            require(rejection["outcome"] == {"kind": "rejected", "error": "parameter_out_of_range"}
                    and submit("3", bad, 200) == dict(rejection, replayed=True),
                    "Domain rejection not retained")
            good = dict(bad, value=0.04)
            timed = submit("4", good)
            require(timed["outcome"]["kind"] == "queued" and
                    timed["outcome"]["clock_epoch"] == caps["clock_epoch"] and
                    int(timed["outcome"]["scheduled_frame"]) >= 0 and
                    submit("4", good) == dict(timed, replayed=True), "Timed receipt replay")
            require(post2("streams/close", {"stream_id": sid}) == {"closed": True},
                    "Stream close failed")
            require(submit("4", good, 404) == {"error": "unknown_stream"}, "Closed stream replay")
            require(completed(mute_id, True), "Stream close changed mute")
            info = read2("session")
            require(info["id"] == definition["id"] and
                    info["label"] == definition["label"] and
                    info["schema_version"] == definition["schema_version"],
                    "Incorrect session identity")
            require(read2("graphs", auth=False, code=401) == {"error": "unauthorized"},
                    "v2 read authentication")
            error("/v2/graphs", "invalid_query", 400)
            error("/v2/graphs?generation=" + stale, "stale_generation", 409)
            for query in ("&limit=0", "&limit=65", "&offset=01", "&offset=-1",
                          "&limit=1&limit=2", "&unexpected=1", "&"):
                require(read2("graphs", query, 400) == {"error": "invalid_query"},
                        "Invalid pagination accepted: " + query)
            require(read2("graphs", "&offset=3", 400) == {"error": "invalid_offset"},
                    "Invalid offset accepted")
            require(read2("status", "&limit=1", 400) == {"error": "invalid_query"},
                    "Paging on scalar endpoint")
            for path, identifier, code in (
                ("graphs/missing/modules", "unknown_graph", 404),
                ("graphs/missing/parameters", "unknown_graph", 404),
                ("graphs/missing/modules/synth/panic", "unknown_graph", 404),
                ("graphs/voice/modules/missing/panic", "unknown_module", 404),
                ("queues/missing/cancel", "unknown_queue", 404),
                ("graphs/monitor/modules/gain/panic", "emergency_unsupported", 409),
                ("queues/" + control_queue + "/cancel", "emergency_unsupported", 409),
            ):
                require(read2(path, code=code) == {"error": identifier},
                        "Incorrect resource error: " + path)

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
            graphs = enumerate2("graphs")
            require([g["id"] for g in graphs] == ["voice", "monitor"], "Graph page order")
            require(graphs[1]["label"] is None and graphs[1]["label_omitted"],
                    "Oversized label not explicitly omitted")
            end = read2("graphs", "&offset=2")
            require(end["items"] == [] and end["next_offset"] is None, "End page")
            buses2 = enumerate2("buses")
            require([b["direction"] for b in buses2] == ["input", "output", "output"]
                    and [b["channels"] for b in buses2] == [1, 2, 1], "Bus page order/width")
            modules = enumerate2("graphs/voice/modules")
            supported = {m["id"] for m in modules if m["panic_supported"]}
            require(supported == ({"synth"} if polyphonic else set()),
                    "Incorrect module emergency capabilities")
            require(enumerate2("graphs/monitor/parameters") == [], "Empty parameters")
            params = enumerate2("graphs/voice/parameters")
            require(any(p["key"] == control_key and p["requested"] == 0.04
                        for p in params), "v2 parameter descriptors")
            page = read2("graphs/voice/parameters")
            require(int(page["applied_sequence"]) > 0 and
                    int(page["applied_frame_end"]) > 0, "Missing publication metadata")
            discovery = enumerate2("queues")
            expected_queues = {"keyboard": "raw_midi", control_queue: "parameter",
                               "not_midi": "unclassified", "unused": "unclassified",
                               "other_midi": "raw_midi"}
            if not polyphonic:
                expected_queues["envelope_control"] = "parameter"
            require({q["id"]: q["kind"] for q in discovery} == expected_queues,
                    "Incorrect queues")
            for q in discovery:
                kind = expected_queues[q["id"]]
                require(q["midi"] == (kind == "raw_midi") and
                        q["parameter"] == (kind == "parameter") and
                        q["source"] == ("none" if kind == "unclassified" else "service") and
                        q["native_indices"] == [] and
                        q["midi_writable"] == (kind == "raw_midi") and
                        q["cancel_supported"] == (kind == "raw_midi"),
                        "Incorrect queue capabilities/ownership")

            sid = post2("streams/open", {})["stream_id"]
            sequence = 1
            def command2(command, code=202):
                nonlocal sequence
                result = submit(str(sequence), command, code)
                sequence += 1
                return result

            def reject2(command, identifier):
                result = command2(command, 200)
                require(result["outcome"] == {"kind": "rejected", "error": identifier},
                        "Wrong domain rejection: " + repr(result))
                return result

            def midi2(queue, values, frame=None):
                return {"type": "midi", "queue": queue, "bytes": values,
                        "schedule": {"clock_epoch": caps["clock_epoch"], "frame": frame}}

            def emergency_complete(path, ident):
                s = read2(path)
                return s if s["completed_id"] == ident and not s["pending"] else None

            reject2(midi2("other_midi", [144, 60, 100], "0"), "schedule_too_early")
            cap_now = request("/v2/capabilities")
            future = (int(cap_now["clock_anchor_frame"]) +
                      int(1.5 * cap_now["sample_rate"]))
            midi_future = midi2("other_midi", [144, 60, 100], str(future))
            accepted = command2(midi_future)
            require(accepted["outcome"]["scheduled_frame"] == str(future) and
                    accepted["outcome"]["adjustment_frames"] == "0" and
                    submit(str(sequence - 1), midi_future) == dict(accepted, replayed=True),
                    "Explicit frame receipt")
            cancel = {"type": "cancel", "queue": "other_midi"}
            c2 = command2(cancel)
            require(submit(str(sequence - 1), cancel) == dict(c2, replayed=True),
                    "Cancel replay")
            done = wait_until(lambda: emergency_complete(
                "queues/other_midi/cancel", c2["outcome"]["request_id"]))
            require(done["batches"] == "1" and done["discarded_events"] == "1",
                    "Future MIDI was not cancelled")
            c2 = command2({"type": "cancel", "queue": "keyboard"})
            require(wait_until(lambda: emergency_complete(
                "queues/keyboard/cancel", c2["outcome"]["request_id"]))["batches"] == "1",
                "Queue cancellation acknowledgement missing")
            reject2({"type": "cancel", "queue": control_queue}, "emergency_unsupported")
            reject2({"type": "cancel", "queue": "missing"}, "unknown_queue")
            reject2({"type": "panic", "graph": "monitor", "module": "gain"},
                    "emergency_unsupported")
            reject2({"type": "panic", "graph": "missing", "module": "synth"}, "unknown_graph")
            reject2({"type": "panic", "graph": "voice", "module": "missing"}, "unknown_module")
            if polyphonic:
                panic = {"type": "panic", "graph": "voice", "module": "synth"}
                p2 = command2(panic)
                require(submit(str(sequence - 1), panic) == dict(p2, replayed=True),
                        "Panic replay")
                require(wait_until(lambda: emergency_complete(
                    "graphs/voice/modules/synth/panic", p2["outcome"]["request_id"]))["batches"]
                    == "1", "Panic completion missing")

            for queue in ("missing", "not_midi", "unused", control_queue):
                reject2(midi2(queue, [144, 69, 100]), "unknown_or_non_midi_queue")
            reject2(midi2("keyboard", [144, 69, 128]), "invalid_midi")
            reject2(midi2("keyboard", [144, 69]), "invalid_midi")
            require(submit(str(sequence), midi2("keyboard", []), 400) ==
                    {"error": "malformed_command"}, "Empty MIDI accepted")
            reject2(dict(good, graph="monitor", input="midi", key="gain"),
                    "unknown_parameter")

            base = "graphs/voice/parameters"
            def gain():
                return next(x for x in read2(base)["items"]
                            if x["input"] == control_input and x["key"] == control_key)
            require(gain()["requested"] == 0.04 and gain()["writable"],
                    "Initial requested value missing")
            def applied_gain(expected):
                data = read2(base)
                value = next(x for x in data["items"]
                             if x["input"] == control_input and x["key"] == control_key)
                if data["applied_sequence"] == "0":
                    require(data["applied_frame_end"] is None and value["applied"] is None,
                            "Premature applied state")
                    return None
                require(int(data["applied_frame_end"]) > 0, "Invalid snapshot frame")
                return data if value["applied"] == expected else None
            initial_applied = wait_until(lambda: applied_gain(0.04))
            read2(base, code=401, auth=False)
            client = example.with_name("sessionctl.py")
            result = subprocess.run(
                [sys.executable, str(client), "--port", str(port),
                 "set", "voice", control_input, control_key, "0.125"],
                env=env, capture_output=True, timeout=5)
            require(result.returncode == 0 and
                    json.loads(result.stdout)["outcome"]["kind"] == "queued",
                    "Independent sessionctl failed: " + repr(result.stderr))
            require(gain()["requested"] == 0.125, "Requested target missing")
            listing = subprocess.run(
                [sys.executable, str(client), "--port", str(port),
                 "parameters", "voice"], env=env, capture_output=True, timeout=5)
            require(listing.returncode == 0, "CLI paged discovery failed")
            listing = json.loads(listing.stdout)
            require(listing["generation"] == caps["generation"] and
                    any(p["key"] == control_key and p["requested"] == 0.125
                        for page in listing["pages"] for p in page["items"]) and
                    all("applied_sequence" in page for page in listing["pages"]),
                    "CLI lost page identity or target")
            rejected_cli = subprocess.run(
                [sys.executable, str(client), "--port", str(port),
                 "set", "voice", control_input, control_key, "5"],
                env=env, capture_output=True, timeout=5)
            require(rejected_cli.returncode == 1 and
                    json.loads(rejected_cli.stdout)["outcome"]["error"] ==
                    "parameter_out_of_range", "CLI rejection exit status")
            updated = wait_until(lambda: applied_gain(0.125))
            require(int(updated["applied_sequence"]) > int(initial_applied["applied_sequence"]) and
                    int(updated["applied_frame_end"]) > int(initial_applied["applied_frame_end"]),
                    "Applied target was not a later DSP snapshot")
            reject2(dict(good, value=5), "parameter_out_of_range")
            reject2(dict(good, key="unknown"), "unknown_parameter")
            invalid = dict(env2, stream_id=sid, sequence=str(sequence),
                           command=dict(good, value=float("nan")))
            require(request("/v2/commands", "POST", 400, payload=invalid) ==
                    {"error": "malformed_command"}, "Nonfinite parameter accepted")
            require(post2("commands", {"stream_id": sid, "sequence": str(sequence),
                                       "command": dict(good, value=0.25)}, 401, auth=False)
                    == {"error": "unauthorized"}, "Unauthorized parameter accepted")
            require(gain()["requested"] == 0.125, "Rejected command changed target")
            command2(midi2("keyboard", [144, 69, 100]))
            if polyphonic:
                command2(midi2("keyboard", [144, 72, 100]))
            def frame():
                return int(read2("status")["clock_anchor_frame"] or "0")
            note_frame = wait_until(frame)
            wait_until(lambda: frame() >= note_frame + 8 * int(status["max_block"]))
            require(completed(mute_id, True), "MIDI changed host mute")
            mute_id = command2({"type": "mute", "muted": False})["outcome"]["request_id"]
            wait_until(lambda: completed(mute_id, False))
            command2(midi2("keyboard", [128, 69, 0]))
            if polyphonic:
                command2(midi2("keyboard", [128, 72, 0]))
            start = wait_until(frame)
            wait_until(lambda: frame() >= start + 8 * int(status["max_block"]))
            require(post2("streams/close", {"stream_id": sid}) == {"closed": True},
                    "Final stream close failed")
            require(post2("shutdown", {}, 202) == {"stopping": True},
                    "Graceful shutdown not accepted")
            require(proc.wait(timeout=5) == 0, "Generic service failed")
            output = os.pread(log.fileno(), 65536, 0).decode()
            require("healthy=1" in output and "events_dropped=0" in output and
                    "grafited session saved" in output, output)
            peak = re.search(r"\bpeak=([^ ]+)", output)
            require(peak and 0 < float(peak.group(1)) <= 0.1251,
                    "No valid rendered audio: " + output)
            state = json.loads(saved.read_text(encoding="utf-8"))
            require(state["graphs"][1]["label"] == "M" * 1100, "Stored metadata changed")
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
