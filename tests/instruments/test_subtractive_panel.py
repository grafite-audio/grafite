"""Numerical/transport checks for the independent local browser panel."""
import argparse
from http.client import HTTPConnection
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import threading
import time
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "python"))
sys.path.insert(0, str(ROOT / "examples/instruments/subtractive"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from controller import CONTROLS
from grafite_client import Indeterminate, LocalInstance, Midi, Parameter
from panel import PanelServer, PanelWorker, SCALAR_LIMIT
from test_subtractive_controller import FakeClient

DAEMON = None
TAB = "a" * 32


def wait(predicate, description):
    deadline = time.monotonic() + 8
    while time.monotonic() < deadline:
        value = predicate()
        if value:
            return value
        time.sleep(0.01)
    raise AssertionError("Deadline expired: " + description)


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

    def test_observations_preserve_pages(self):
        snapshot = self.worker.snapshot()
        self.assertEqual([p["applied_frame_end"] for p in snapshot["pages"]],
                         [1024, 1536])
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
        self.assertEqual(self.request("GET", "/../controller.py")[0], 404)
        self.assertEqual(self.request("GET", "/", headers={"Host": "example.org"})[0], 404)
        self.assertEqual(self.api("attach", override={"Origin": "https://example.org"})[0], 403)
        self.assertEqual(self.api("attach", override={"X-Grafite-Panel": "wrong"})[0], 403)
        data = self.ok("attach")
        self.assertEqual(len(data["controls"]), 55)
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
                        "--listen=0", "--state", "--seconds=35",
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
                        self.ok("detach")
                        wait(lambda: self.worker.snapshot()["mode"] == "disconnected", "release")
                        self.assertIsNone(proc.poll(), "panel must not stop daemon")
                        print("panel_controls=55 backend=null requested_applied_cutoff=1234 ordered_receipts=3")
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


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--daemon", required=True, type=Path)
    args = parser.parse_args()
    DAEMON = args.daemon.resolve()
    unittest.main(argv=[sys.argv[0]], verbosity=2)
