"""Numerical/transport checks for the independent local browser panel."""
import argparse
from copy import deepcopy
import math
from http.client import HTTPConnection
import json
import os
import select
import signal
from pathlib import Path
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from urllib.parse import urlsplit
from urllib.request import Request, urlopen

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "python"))
sys.path.insert(0, str(ROOT / "examples/instruments/subtractive"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from controller import CONTROLS, controls_for
from grafite_client import Indeterminate, LocalInstance, Midi, Parameter, Rejected
from panel import PanelServer, PanelWorker, SCALAR_LIMIT
from managed_daemon import ManagedDaemon
from test_subtractive_controller import FakeClient
import patches

DAEMON = None
TAB = "a" * 32


def wait(predicate, description, timeout=8):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        value = predicate()
        if value:
            return value
        time.sleep(0.01)
    raise AssertionError("Deadline expired: " + description)


class PatchTests(unittest.TestCase):
    def test_complete_factory_and_strict_parse(self):
        for item in patches.catalog():
            p = patches.factory(item["id"])
            self.assertEqual(len(p["controls"]), 55)
            self.assertEqual(patches.parse(json.dumps(p)), p)
        p = patches.factory("feedback")
        self.assertEqual(p["controls"]["feedback.enabled"], "off")
        self.assertEqual(p["controls"]["external.enabled"], "off")
        for value in (True, 1.1, float("nan")):
            bad = deepcopy(p)
            bad["controls"]["master.gain"] = value
            with self.assertRaises(ValueError):
                patches.validate(bad)
        bad = deepcopy(p)
        bad["controls"].pop("osc1.level")
        with self.assertRaises(ValueError):
            patches.validate(bad)
        with self.assertRaisesRegex(ValueError, "Duplicate"):
            patches.parse('{"format":"grafite.subtractive.patch","format":"duplicate"}')
        with self.assertRaises(ValueError):
            patches.parse('{"format":"grafite.preset","schema_version":2}')

    def test_capture_requires_complete_applied_page(self):
        controls = patches.factory("default")["controls"]
        values = [dict(name=s.name, applied=controls[s.name],
                       applied_raw=s.encode(controls[s.name]),
                       requested_raw=s.encode(controls[s.name])) for s in CONTROLS]
        page = dict(generation="test", offset=0, total=55,
                    applied_frame_end=512, values=values)
        self.assertEqual(patches.capture("test", [page], "test")["controls"], controls)
        with self.assertRaises(ValueError):
            patches.capture("test", [page, page], "test")
        with self.assertRaises(ValueError):
            patches.capture("test", [page], "stale")
        page["values"][0]["requested_raw"] += 0.25
        with self.assertRaisesRegex(ValueError, "differ"):
            patches.capture("test", [page], "test")


class FakeWorkerTests(unittest.TestCase):
    def setUp(self):
        self.client = FakeClient()
        self.client.generation = "generation"
        self.owner_threads = []
        self.entered = threading.Event()
        self.resume = threading.Event()
        self.block_next = False

        def connect(**kwargs):
            self.owner_threads.append(threading.get_ident())
            self.assertEqual(kwargs, {"instance": TAB})
            return self.client

        original = self.client.stream.submit

        def submit(command):
            self.owner_threads.append(threading.get_ident())
            if self.block_next:
                self.block_next = False
                self.entered.set()
                if not self.resume.wait(5):
                    raise RuntimeError("Test barrier timed out")
            return original(command)

        self.client.stream.submit = submit
        self.worker = PanelWorker(
            discover_fn=lambda: (LocalInstance(TAB, 1, 1234),),
            connect_fn=connect)
        self.worker.submit("discover")
        wait(lambda: self.worker.snapshot()["mode"] == "disconnected", "discovery")
        self.worker.submit("connect", TAB)
        wait(lambda: self.worker.snapshot()["mode"] == "connected", "connect")

    def tearDown(self):
        self.resume.set()
        self.assertTrue(self.worker.close())

    def test_order_coalescing_and_cleanup(self):
        self.block_next = True
        self.worker.submit("set", "master.gain", 0.1)
        self.assertTrue(self.entered.wait(3))
        self.worker.submit("set", "master.gain", 0.11)
        self.worker.submit("set", "master.gain", 0.12)
        self.worker.submit("note_on", 60)
        self.worker.submit("set", "master.gain", 0.13)
        self.worker.submit("note_off", 60)
        self.worker.submit("note_on", 61)
        self.assertEqual(self.worker.snapshot()["pending"], 5)
        self.resume.set()
        wait(lambda: self.worker.snapshot()["completed"] == 6, "receipts")
        self.worker.disconnect()
        wait(lambda: self.worker.snapshot()["mode"] == "disconnected", "disconnect")
        commands = self.client.stream.commands
        self.assertEqual([type(c) for c in commands],
                         [Parameter, Parameter, Midi, Parameter, Midi, Midi, Midi])
        self.assertEqual(commands[1].value, 0.12)
        self.assertEqual(commands[3].value, 0.13)
        self.assertEqual(tuple(commands[-1].bytes), (0x80, 61, 0))
        self.assertTrue(self.client.stream.closed)
        self.assertEqual(len(set(self.owner_threads)), 1)
        self.assertNotEqual(self.owner_threads[0], threading.get_ident())

    def test_bounded_and_reserved_edges(self):
        self.block_next = True
        self.worker.submit("set", "master.gain", 0.1)
        self.assertTrue(self.entered.wait(3))
        for i in range(SCALAR_LIMIT):
            self.worker.submit("set", "filter.cutoff" if i % 2 else "master.gain",
                               440 if i % 2 else 0.05)
        with self.assertRaisesRegex(ValueError, "queue full"):
            self.worker.submit("set", "filter.drive", 2)
        self.worker.submit("note_on", 60)
        self.worker.submit("note_off", 60)
        self.assertEqual(self.worker.snapshot()["pending"], SCALAR_LIMIT + 2)
        self.worker.disconnect()
        self.resume.set()
        wait(lambda: self.worker.snapshot()["mode"] == "disconnected", "disconnect")
        self.assertEqual(len(self.client.stream.commands), 1)

    def test_invalid_and_indeterminate_no_retry(self):
        with self.assertRaises(ValueError):
            self.worker.submit("set", "feedback.level", 5)
        with self.assertRaises(ValueError):
            self.worker.submit("note_on", True)
        self.client.stream.next_outcome = Indeterminate("test")
        self.worker.submit("note_on", 60)
        wait(lambda: self.worker.snapshot()["mode"] == "fault", "fault")
        self.assertTrue(self.client.stream.abandoned)
        self.assertIn("unresolved", self.worker.snapshot()["notice"])
        with self.assertRaises(ValueError):
            self.worker.submit("note_off", 60)
        self.assertEqual(len(self.client.stream.commands), 1)

    def test_patch_generation_and_partial_rejection(self):
        with self.assertRaisesRegex(ValueError, "generation"):
            self.worker.submit("factory", "stale", "osc1")
        self.assertEqual(len(self.client.stream.commands), 0)
        self.block_next = True
        self.worker.submit("factory", "generation", "osc1")
        self.assertTrue(self.entered.wait(3))
        with self.assertRaises(ValueError):
            self.worker.submit("set", "master.gain", 0.2)
        original = self.client.stream.submit
        # The in-flight first write is blocked before admission; arrange
        # a rejected second write without replay or rollback.
        def reject_second(command):
            self.client.stream.next_outcome = Rejected("test rejected")
            return original(command)
        self.client.stream.submit = reject_second
        self.resume.set()
        wait(lambda: self.worker.snapshot()["mode"] == "connected", "partial recall")
        patch = self.worker.snapshot()["patch"]
        self.assertEqual(patch["status"], "rejected")
        self.assertEqual(patch["admitted"], 1)
        self.assertEqual(len(self.client.stream.commands), 2)

    def test_disconnect_cancels_unsubmitted_patch(self):
        self.block_next = True
        self.worker.submit("factory", "generation", "filter")
        self.assertTrue(self.entered.wait(3))
        self.worker.disconnect()
        self.resume.set()
        wait(lambda: self.worker.snapshot()["mode"] == "disconnected", "cancel recall")
        patch = self.worker.snapshot()["patch"]
        self.assertEqual(patch["status"], "cancelled")
        self.assertEqual(patch["admitted"], 1)
        self.assertEqual(len(self.client.stream.commands), 1)

    def test_indeterminate_patch_never_replayed(self):
        self.client.stream.next_outcome = Indeterminate("test")
        self.worker.submit("factory", "generation", "osc1")
        wait(lambda: self.worker.snapshot()["mode"] == "fault", "uncertain patch")
        patch = self.worker.snapshot()["patch"]
        self.assertEqual(patch["status"], "indeterminate")
        self.assertEqual(patch["admitted"], 0)
        self.assertIn("current", patch)
        self.assertEqual(len(self.client.stream.commands), 1)
        self.assertTrue(self.client.stream.abandoned)

    def test_held_keys_prevent_patch_recall(self):
        self.worker.submit("note_on", 60)
        wait(lambda: self.worker.snapshot()["completed"] == 1, "note on")
        self.worker.submit("factory", "generation", "osc1")
        wait(lambda: self.worker.snapshot()["mode"] == "connected", "recall denied")
        self.assertEqual(self.worker.snapshot()["patch"]["status"], "rejected")
        self.assertEqual(len(self.client.stream.commands), 1)
        self.worker.submit("note_off", 60)
        wait(lambda: self.worker.snapshot()["completed"] == 2, "note off")

    def test_observations_use_one_bounded_page(self):
        snapshot = self.worker.snapshot()
        self.assertEqual([p["applied_frame_end"] for p in snapshot["pages"]],
                         [1024])
        self.assertEqual(sum(len(p["values"]) for p in snapshot["pages"]), 55)


class ServerTests(unittest.TestCase):
    def setUp(self):
        self.worker = PanelWorker()
        self.server = PanelServer(self.worker)
        self.stop = threading.Event()
        def run():
            while not self.stop.is_set():
                self.server.handle_request()
                self.server.expire()
        self.thread = threading.Thread(target=run)
        self.thread.start()

    def tearDown(self):
        self.stop.set()
        self.thread.join(3)
        self.assertFalse(self.thread.is_alive())
        self.server.server_close()
        self.assertTrue(self.worker.close())

    def request(self, method, path, body=None, headers=None):
        conn = HTTPConnection("127.0.0.1", self.server.server_port, timeout=3)
        try:
            conn.request(method, path, body=body, headers=headers or {})
            response = conn.getresponse()
            return response.status, dict(response.getheaders()), response.read()
        finally:
            conn.close()

    def api(self, action, args=(), *, tab=TAB, override=None):
        headers = {"Content-Type": "application/json",
                   "Origin": self.server.origin,
                   "X-Grafite-Panel": self.server.token}
        headers.update(override or {})
        code, _, data = self.request("POST", "/api",
            json.dumps(dict(tab=tab, action=action, args=list(args))), headers)
        return code, json.loads(data)

    def ok(self, action, args=(), **kwargs):
        code, data = self.api(action, args, **kwargs)
        self.assertEqual(code, 200, data)
        return data

    def test_private_adapter_access_and_lease(self):
        code, headers, body = self.request("GET", "/")
        self.assertEqual(code, 200)
        self.assertIn(b"GRAFITE", body)
        self.assertNotIn(self.server.token.encode(), body)
        self.assertIn("frame-ancestors 'none'", headers["Content-Security-Policy"])
        self.assertIn("img-src 'self'", headers["Content-Security-Policy"])
        self.assertIn(b'src="/grafite-logo.svg"', body)
        code, headers, body = self.request("GET", "/grafite-logo.svg")
        self.assertEqual(code, 200)
        self.assertEqual(headers["Content-Type"], "image/svg+xml")
        self.assertEqual(body, (ROOT / "logo/grafite-logo.svg").read_bytes())
        self.assertEqual(self.request("GET", "/grafite-logo.svg?x=1")[0], 404)
        self.assertEqual(self.request("GET", "/../controller.py")[0], 404)
        self.assertEqual(self.request("GET", "/", headers={"Host": "example.org"})[0], 404)
        self.assertEqual(self.api("attach", override={"Origin": "https://example.org"})[0], 403)
        self.assertEqual(self.api("attach", override={"X-Grafite-Panel": "wrong"})[0], 403)
        data = self.ok("attach")
        self.assertEqual(len(data["controls"]), 55)
        self.assertEqual(data["defaults"], patches.factory("default")["controls"])
        self.assertIsNone(self.ok("snapshot")["defaults"])
        self.assertEqual(self.api("attach", tab="b"*32)[0], 400)
        self.assertEqual(self.api("set", ["master.gain", 0.1], tab="b"*32)[0], 400)
        self.assertEqual(self.api("set", ["master.gain", 0.1])[0], 400)
        self.server.deadline = 0.0
        self.assertEqual(self.api("snapshot")[0], 400)
        self.ok("attach", tab="b"*32)
        self.ok("detach", tab="b"*32)
        self.assertEqual(self.api("snapshot", tab="b"*32)[0], 400)

    def test_actual_null_daemon(self):
        self.assertIsNotNone(DAEMON)
        with tempfile.TemporaryDirectory(prefix="grafite-panel-") as root:
            old_runtime = os.environ.get("GRAFITE_RUNTIME_DIR")
            old_token = os.environ.pop("GRAFITED_TOKEN", None)
            os.environ["GRAFITE_RUNTIME_DIR"] = str(Path(root) / "runtime")
            try:
                with tempfile.TemporaryFile() as log:
                    proc = subprocess.Popen([str(DAEMON), "--backend=null", "--no-midi",
                        "--listen=0", "--state", "--seconds=65",
                        "--session=" + str(ROOT / "examples/instruments/subtractive/subtractive.session.json")],
                        stdout=log, stderr=subprocess.STDOUT)
                    try:
                        from grafite_client import discover
                        wait(lambda: discover(), "daemon discovery")
                        self.ok("attach")
                        self.ok("discover")
                        state = wait(lambda: (s if (s := self.ok("snapshot")["state"])["instances"] else None),
                                     "panel discovery")
                        self.assertEqual(len(state["instances"]), 1)
                        self.ok("connect", [state["instances"][0]["instance"]])
                        state = wait(lambda: (s if (s := self.ok("snapshot")["state"])["mode"] == "connected" else None),
                                     "panel connection")
                        self.assertEqual(state["playback"]["status"]["backend"], "null")
                        self.assertTrue(state["playback"]["midi_writable"])
                        self.assertEqual(sum(len(p["values"]) for p in state["pages"]), len(CONTROLS))
                        generation = state["generation"]
                        defaults = {v["name"]: v["requested"] for p in state["pages"] for v in p["values"]}
                        for spec in CONTROLS:
                            self.assertTrue(math.isclose(spec.encode(defaults[spec.name]),
                                                         spec.encode(patches.BASE[spec.name]),
                                                         rel_tol=1e-9, abs_tol=1e-9), spec.name)
                        self.ok("set", ["filter.cutoff", 1234])
                        self.ok("note_on", [60])
                        def applied():
                            s = self.ok("snapshot")["state"]
                            values = {v["name"]: v for p in s["pages"] for v in p["values"]}
                            return (s["completed"] >= 2 and
                                    values["filter.cutoff"]["requested"] == 1234 and
                                    values["filter.cutoff"]["applied"] == 1234)
                        wait(applied, "applied cutoff and note admission")
                        self.ok("note_off", [60])
                        wait(lambda: self.ok("snapshot")["state"]["completed"] == 3, "note off")
                        # Complete recall, ordered admission, coherent
                        # applied capture and an imported saved patch.
                        self.assertEqual(self.api("factory", ["stale", "osc1"])[0], 400)
                        self.ok("factory", [generation, "osc1"])
                        def recalled():
                            s = self.ok("snapshot")["state"]
                            if s["mode"] == "fault":
                                raise AssertionError(s["notice"])
                            return s if s["patch"]["status"] == "admitted" else None
                        result = wait(recalled, "55 patch admissions", timeout=20)
                        self.assertEqual(result["patch"]["admitted"], 55)
                        self.assertEqual(result["completed"], 58)
                        desired = patches.factory("osc1")["controls"]
                        def targets_match():
                            s = self.ok("snapshot")["state"]
                            values = {v["name"]: v for p in s["pages"] for v in p["values"]}
                            return all(math.isclose(spec.encode(values[spec.name]["applied"]),
                                              spec.encode(desired[spec.name]), rel_tol=1e-7, abs_tol=1e-9)
                                       for spec in CONTROLS)
                        wait(targets_match, "all patch targets applied")
                        self.ok("capture", [generation, "Round trip"])
                        captured = wait(lambda: (s if (s := self.ok("snapshot")["state"])["patch"]["status"] == "captured" else None),
                                        "coherent capture")
                        patch = captured["patch"]["data"]
                        self.assertEqual(patch["label"], "Round trip")
                        for spec in CONTROLS:
                            self.assertTrue(math.isclose(spec.encode(patch["controls"][spec.name]),
                                                         spec.encode(desired[spec.name]), rel_tol=1e-7, abs_tol=1e-9))
                        patch["controls"]["master.gain"] = 0.8
                        self.ok("recall", [generation, json.dumps(patch)])
                        result = wait(recalled, "imported patch admissions", timeout=20)
                        self.assertEqual(result["completed"], 113)
                        def master_applied():
                            s = self.ok("snapshot")["state"]
                            values = {v["name"]: v for p in s["pages"] for v in p["values"]}
                            return values["master.gain"]["applied"] == 0.8
                        wait(master_applied, "new master limit")
                        self.ok("detach")
                        wait(lambda: self.worker.snapshot()["mode"] == "disconnected", "release")
                        self.assertIsNone(proc.poll(), "panel must not stop daemon")
                        print("panel_controls=55 backend=null requested_applied_cutoff=1234 ordered_receipts=3 patch_admissions=110 master_applied=0.8")
                    except Exception:
                        # Keep the original assertion/transport failure.
                        # Read the daemon's final diagnostics after termination.
                        if proc.poll() is None:
                            proc.terminate()
                            proc.wait(timeout=5)
                        log.seek(0)
                        print(log.read().decode(errors="replace")[-12000:])
                        raise
                    finally:
                        if proc.poll() is None:
                            proc.terminate()
                        proc.wait(timeout=5)
                        if proc.returncode != 0:
                            log.seek(0)
                            print(log.read().decode(errors="replace"))
                        self.assertEqual(proc.returncode, 0)
            finally:
                if old_runtime is None:
                    os.environ.pop("GRAFITE_RUNTIME_DIR", None)
                else:
                    os.environ["GRAFITE_RUNTIME_DIR"] = old_runtime
                if old_token is not None:
                    os.environ["GRAFITED_TOKEN"] = old_token


class PolyPanelTests(unittest.TestCase):
    def ready(self, worker, mode):
        state = wait(lambda: (s if (s := worker.snapshot())["mode"] in
                                   ("connected", "fault") else None),
                     "panel ready", timeout=15)
        self.assertEqual(state["mode"], "connected", state["notice"])
        self.assertEqual(state["playback"]["instrument_mode"], mode)
        self.assertEqual(set(state["playback"]["available_controls"]),
                         {spec.name for spec in controls_for(mode)})
        return state

    def applied(self, worker, **targets):
        def match():
            state = worker.snapshot()
            if state["mode"] == "fault":
                raise AssertionError(state["notice"])
            values = {v["name"]: v for p in state["pages"] for v in p["values"]}
            return all(values.get(key, {}).get("applied") == value
                       for key, value in targets.items())
        wait(match, "applied targets")

    def captured(self, worker, generation):
        worker.submit("capture", generation, "Round trip")
        state = wait(lambda: (s if (s := worker.snapshot())["mode"] in
                                   ("connected", "fault") else None), "capture")
        self.assertEqual(state["patch"]["status"], "captured", state)
        return state["patch"]["data"]

    def recall(self, worker, generation, factory=None, patch=None):
        if factory:
            worker.submit("factory", generation, factory)
        else:
            worker.submit("recall", generation, json.dumps(patch))
        state = wait(lambda: (s if (s := worker.snapshot())["mode"] in
                                   ("connected", "fault") else None),
                     "recall", timeout=20)
        self.assertEqual(state["patch"]["status"], "admitted", state)
        return state["patch"]

    def test_external_poly_panel(self):
        owner = ManagedDaemon(DAEMON, "null")
        worker = PanelWorker()
        try:
            client = owner.start(8, patches.BASE, lambda: False)
            worker.submit("discover")
            state = wait(lambda: (s if (s := worker.snapshot())["instances"]
                                  else None), "discovered instance")
            worker.submit("connect", state["instances"][0]["instance"])
            state = self.ready(worker, "poly")
            self.assertFalse(state["managed"])
            self.assertIsNone(state["configured_voices"])
            self.assertIsNone(state["playback"]["logical_input"])
            g = state["generation"]
            self.assertEqual(g, client.generation)
            with self.assertRaises(ValueError):
                worker.submit("configure", g, 4)
            with self.assertRaises(ValueError):
                worker.submit("set", "keyboard.glide", 1)
            with self.assertRaises(ValueError):
                worker.submit("factory", g, "feedback")
            report = self.recall(worker, g, factory="osc1")
            self.assertEqual(report["admitted"], 47)
            self.assertEqual(len(report["skipped"]), 8)
            self.applied(worker, **{"master.gain": 0.16, "osc1.waveform": "sine"})
            patch = self.captured(worker, g)
            self.assertEqual(patch["schema_version"], 2)
            self.assertEqual(patch["mode"], "poly")
            self.assertEqual(len(patch["controls"]), 47)
            self.assertEqual(patches.parse(json.dumps(patch)), patch)
            invalid = deepcopy(patch)
            invalid["controls"]["keyboard.glide"] = 0
            with self.assertRaises(ValueError):
                patches.validate(invalid)
            worker.disconnect()
            wait(lambda: worker.snapshot()["mode"] == "disconnected", "detach")
            self.assertIsNone(owner.process.poll(), "external daemon must survive detach")
        finally:
            self.assertTrue(worker.close())
            owner.close()

    def test_managed_cli_signals(self):
        for signum in (signal.SIGINT, signal.SIGTERM):
            with self.subTest(signal=signum):
                with tempfile.TemporaryDirectory(prefix="grafite-panel-cli-") as root:
                    env = os.environ.copy()
                    env.update(TMPDIR=root, PYTHONPATH=str(ROOT / "python"))
                    proc = subprocess.Popen(
                        [sys.executable,
                         str(ROOT / "examples/instruments/subtractive/panel.py"),
                         "--managed", "--backend=null", "--voices=4",
                         "--daemon", str(DAEMON)],
                        env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                        text=True, start_new_session=True)
                    try:
                        self.assertTrue(select.select([proc.stdout], [], [], 10)[0])
                        line = proc.stdout.readline()
                        self.assertTrue(line.startswith("Open "), line)
                        url = urlsplit(line.strip().split()[1])
                        origin = f"{url.scheme}://{url.netloc}"

                        def api(action, args=()):
                            body = json.dumps(dict(tab=TAB, action=action,
                                                   args=list(args))).encode()
                            request = Request(origin + "/api", data=body,
                                              headers={"Origin": origin,
                                                       "Content-Type": "application/json",
                                                       "X-Grafite-Panel": url.fragment})
                            with urlopen(request, timeout=3) as response:
                                return json.load(response)["state"]

                        api("attach")
                        api("configure", (None, 4))
                        state = wait(lambda: (s if (s := api("snapshot"))["mode"]
                                              in ("connected", "fault") else None),
                                     "managed CLI start", timeout=15)
                        self.assertEqual(state["mode"], "connected", state["notice"])
                        descriptors = list(Path(root).glob("grafite-panel-*/grafited-*.json"))
                        self.assertEqual(len(descriptors), 1)
                        child = json.loads(descriptors[0].read_text())["pid"]
                        self.assertEqual(os.getpgid(child), child)
                        os.killpg(proc.pid, signum)
                        output, _ = proc.communicate(timeout=35)
                        self.assertEqual(proc.returncode, 0, output)
                        self.assertFalse(descriptors[0].exists(), "owned service survived")
                    finally:
                        if proc.poll() is None:
                            proc.send_signal(signal.SIGTERM)
                            proc.communicate(timeout=35)

    def test_managed_failed_switch_stops_only_owned_child(self):
        owner = ManagedDaemon(DAEMON, "null")
        worker = PanelWorker(managed=owner)
        try:
            worker.submit("configure", None, 1)
            state = self.ready(worker, "mono")
            old = owner.process
            owner.binary = Path(owner.directory.name) / "missing-grafited"
            worker.submit("configure", state["generation"], 8)
            failed = wait(lambda: (s if (s := worker.snapshot())["mode"] == "fault"
                                   else None), "managed failed switch")
            self.assertIsNone(failed["generation"])
            self.assertIsNone(failed["playback"])
            self.assertIsNotNone(old.poll())
            self.assertIsNone(owner.process)
        finally:
            self.assertTrue(worker.close())

    def test_managed_voice_switch_and_mute(self):
        owner = ManagedDaemon(DAEMON, "null")
        worker = PanelWorker(managed=owner, voices=1)
        try:
            self.assertIsNone(owner.process, "attach must not start daemon")
            worker.submit("configure", None, 1)
            state = self.ready(worker, "mono")
            g = state["generation"]
            self.assertTrue(state["playback"]["status"]["host_mute"]["completed_muted"])
            original = owner.process
            self.assertEqual(os.getpgid(original.pid), original.pid,
                             "Ctrl-C of panel must not interrupt owned daemon")
            worker.submit("set", "keyboard.glide", 0.125)
            worker.submit("set", "filter.cutoff", 1234)
            worker.submit("set", "master.gain", 0.16)
            self.applied(worker, **{"keyboard.glide": 0.125, "filter.cutoff": 1234,
                                   "master.gain": 0.16})
            worker.submit("note_on", 60)
            wait(lambda: worker.snapshot()["receipt"]["action"] == "note_on", "held")
            worker.submit("configure", g, 4)
            self.ready(worker, "mono")
            self.assertIs(owner.process, original)
            self.assertIn("Release", worker.snapshot()["notice"])
            worker.submit("note_off", 60)
            wait(lambda: worker.snapshot()["receipt"]["action"] == "note_off", "release")
            worker.submit("configure", g, 4)
            state = self.ready(worker, "poly")
            self.assertIsNotNone(original.poll())
            self.assertNotEqual(state["generation"], g)
            self.assertEqual(state["configured_voices"], 4)
            self.assertTrue(state["playback"]["status"]["host_mute"]["completed_muted"])
            g2 = state["generation"]
            self.applied(worker, **{"filter.cutoff": 1234, "master.gain": 0.16})
            with self.assertRaises(ValueError):
                worker.submit("configure", g, 8)
            worker.submit("set", "filter.cutoff", 2345)
            self.applied(worker, **{"filter.cutoff": 2345})
            poly = self.captured(worker, g2)
            for count in (8, 16, 2, 1):
                old = owner.process
                worker.submit("configure", g2, count)
                state = self.ready(worker, "mono" if count == 1 else "poly")
                self.assertEqual(state["configured_voices"], count)
                self.assertNotEqual(state["generation"], g2)
                self.assertTrue(state["playback"]["status"]["host_mute"]["completed_muted"])
                self.assertIsNotNone(old.poll())
                g2 = state["generation"]
            self.applied(worker, **{"keyboard.glide": 0.125, "filter.cutoff": 2345})
            report = self.recall(worker, g2, patch=poly)
            self.assertEqual(report["admitted"], 47)
            self.assertEqual(len(report["preserved"]), 8)
            self.applied(worker, **{"keyboard.glide": 0.125, "filter.cutoff": 2345})
            old = owner.process
            worker.disconnect()
            wait(lambda: worker.snapshot()["mode"] == "disconnected", "stop")
            self.assertIsNotNone(old.poll())
            self.assertIsNone(owner.process)
            print("managed_voice_counts=1,4,8,16,2,1 poly_controls=47 "
                  "mono_controls=55 skipped=8 preserved=8 start_muted=1")
        finally:
            self.assertTrue(worker.close())


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--daemon", required=True, type=Path)
    args = parser.parse_args()
    DAEMON = args.daemon.resolve()
    unittest.main(argv=[sys.argv[0]], verbosity=2)
