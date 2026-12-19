"""Independent SDK state-machine and actual socket framing tests."""
from copy import copy, deepcopy
import json
from pathlib import Path
import socket
import sys
import threading
import time
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))
from grafite_client import (
    Cancel, Client, ClientError, Indeterminate, Midi, Mute, Operation,
    Panic, Parameter, ProtocolError, Queued, Rejected, RemoteError,
    Schedule, TransportError, UncertainSubmission,
)
from grafite_client._transport import Transport
from cpp_client_driver import CAPS

GEN = "a" * 32
TOKEN = "b" * 64


class Scripted:
    def __init__(self):
        self.calls = []
        self.responses = [
            (200, deepcopy(CAPS)),
            (200, {"generation": GEN, "stream_id": "1", "next_sequence": "1"}),
        ]

    def request(self, method, path, body=None):
        self.calls.append((method, path, body))
        result = self.responses.pop(0)
        if isinstance(result, Exception):
            raise result
        return result


def receipt(sequence, outcome, status=202, replayed=False):
    return status, {"generation": GEN, "stream_id": "1", "sequence": str(sequence),
                    "replayed": replayed, "outcome": outcome}


class StreamTests(unittest.TestCase):
    def setUp(self):
        self.wire = Scripted()
        with patch("grafite_client.client.Transport", return_value=self.wire):
            self.client = Client(8765, TOKEN)
        self.stream = self.client.open_stream()

    def test_stream_copy_and_capabilities(self):
        for f in (copy, deepcopy):
            with self.assertRaises(TypeError):
                f(self.stream)
        self.assertEqual(self.client.capabilities.clock_epoch, 1)
        self.assertEqual(self.client.capabilities.command_types[0], "parameter")

    def test_malformed_typed_reads(self):
        for bad in (
            {"id": "a", "label": "", "label_omitted": True},
            {"id": "invalid/key", "label": None, "label_omitted": True},
            {"id": "a", "label": "è" * 600, "label_omitted": False},
        ):
            self.wire.responses.append((200, {"generation": GEN, "offset": 0, "total": 1,
                                             "items": [bad], "next_offset": None}))
            with self.assertRaises(ProtocolError):
                list(self.client.graphs())

    def test_discrete_parameter_metadata(self):
        from grafite_client import ParameterChoice
        from grafite_client._reads import scalar, wire
        legacy = {"input": "control", "key": "mode", "label": "Mode",
                  "unit": "", "label_omitted": False, "unit_omitted": False,
                  "minimum": -2, "maximum": 5, "default": 0,
                  "requested": 5, "applied": 0, "writable": True}
        self.assertEqual(scalar(legacy).choices, ())
        self.assertNotIn("choices", wire(scalar(legacy)))
        choices = [{"value": -2, "key": "negative"}, {"value": 0, "key": "off"},
                   {"value": 5, "key": "high"}]
        data = dict(legacy, choices=choices)
        result = scalar(data)
        self.assertEqual(result.choices[0], ParameterChoice(-2, "negative"))
        self.assertEqual(wire(result)["choices"], choices)
        for bad in (dict(data, choices=[]), dict(data, choices=None),
                    dict(data, choices=list(reversed(choices))),
                    dict(data, choices=[choices[0], choices[0], choices[2]]),
                    dict(data, choices=[choices[0], {"value": 0, "key": "negative"}, choices[2]]),
                    dict(data, choices=[choices[0], {"value": 0.0, "key": "off"}, choices[2]]),
                    dict(data, choices=[choices[0], {"value": 0, "key": "bad/key"}, choices[2]]),
                    dict(data, requested=1), dict(data, applied=0.5),
                    dict(data, default=3), dict(data, minimum=-3)):
            with self.subTest(bad=bad), self.assertRaises(ProtocolError):
                scalar(bad)

    def test_exact_retry_and_sequence(self):
        self.wire.responses += [
            TransportError("lost"), receipt(1, {"kind": "operation", "request_id": "7"},
                                            replayed=True),
            receipt(2, {"kind": "rejected", "error": "parameter_out_of_range"}, 200),
            receipt(3, {"kind": "queued", "clock_epoch": "1",
                        "scheduled_frame": "18446744073709551615", "adjustment_frames": "0"}),
            (200, {"closed": True}),
        ]
        with self.assertRaises(UncertainSubmission):
            self.stream.submit(Mute(True))
        self.assertTrue(self.stream.pending)
        with self.assertRaises(ClientError):
            self.stream.submit(Mute(False))
        with self.assertRaises(ClientError):
            self.stream.close()
        self.assertEqual(self.stream.retry().outcome, Operation(7))
        self.assertEqual(self.wire.calls[-1], self.wire.calls[-2])
        self.assertEqual(self.stream.submit(Parameter("g", "i", "k", 5, self.client.arrival())).outcome,
                         Rejected("parameter_out_of_range"))
        result = self.stream.submit(Midi("q", (144, 60, 100), self.client.at_frame(2**64 - 1)))
        self.assertEqual(result.outcome, Queued(1, 2**64 - 1, 0))
        self.assertEqual(json.loads(self.wire.calls[-1][2])["command"]["schedule"]["frame"],
                         "18446744073709551615")
        self.stream.close()
        with self.assertRaises(ClientError):
            self.stream.submit(Mute(False))

    def test_retry_expiry_faults(self):
        self.wire.responses += [TransportError("lost"), RemoteError(404, "unknown_stream")]
        with self.assertRaises(UncertainSubmission):
            self.stream.submit(Cancel("q"))
        with self.assertRaises(RemoteError):
            self.stream.retry()
        self.assertTrue(self.stream.faulted)
        self.assertTrue(self.stream.pending)
        with self.assertRaises(ClientError):
            self.stream.retry()
        self.stream.abandon()
        self.assertEqual(len(self.wire.calls), 4)

    def test_indeterminate_and_invalid_input(self):
        with self.assertRaises(ValueError):
            self.stream.submit(Parameter("g", "i", "k", float("nan"), Schedule(1)))
        with self.assertRaises(ValueError):
            self.stream.submit(Midi("q", (256,), Schedule(1)))
        with self.assertRaises(ValueError):
            self.stream.submit(Panic("bad/key", "m"))
        self.assertFalse(self.stream.pending)
        self.wire.responses.append(receipt(
            1, {"kind": "indeterminate", "error": "admission_indeterminate"}, 200))
        self.assertIsInstance(self.stream.submit(Panic("g", "m")).outcome, Indeterminate)
        self.assertTrue(self.stream.faulted)
        with self.assertRaises(ClientError):
            self.stream.submit(Mute(True))

    def test_bad_receipt_is_uncertain(self):
        self.wire.responses.append(receipt(2, {"kind": "operation", "request_id": "1"}))
        with self.assertRaises(UncertainSubmission):
            self.stream.submit(Mute(True))
        self.assertTrue(self.stream.pending)

    def test_receipt_type_mismatch_is_uncertain(self):
        self.wire.responses.append(receipt(
            1, {"kind": "queued", "clock_epoch": "1",
                "scheduled_frame": "10", "adjustment_frames": "0"}))
        with self.assertRaises(UncertainSubmission):
            self.stream.submit(Mute(True))
        self.assertTrue(self.stream.pending)

    def test_first_outer_malformed_does_not_consume(self):
        self.wire.responses += [RemoteError(400, "malformed_command"),
                                receipt(1, {"kind": "operation", "request_id": "1"})]
        with self.assertRaises(RemoteError):
            self.stream.submit(Mute(True))
        self.assertFalse(self.stream.pending)
        self.assertEqual(self.stream.submit(Mute(False)).sequence, 1)

    def test_pages_use_returned_offset(self):
        self.wire.responses += [
            (200, {"generation": GEN, "offset": 0, "total": 3,
                   "items": [{"id": "a", "label": None, "label_omitted": True}], "next_offset": 1}),
            (200, {"generation": GEN, "offset": 1, "total": 3,
                   "items": [{"id": "b", "label": "", "label_omitted": False}, {"id": "c", "label": "C", "label_omitted": False}], "next_offset": None}),
        ]
        pages = list(self.client.graphs(limit=3))
        self.assertEqual([p.offset for p in pages], [0, 1])
        self.assertIsNone(pages[0].items[0].label)
        self.assertEqual(pages[1].items[0].label, "")
        self.assertIn("&offset=1&limit=3", self.wire.calls[-1][1])
        self.wire.responses.append((200, {"generation": GEN, "offset": 0, "total": 2,
                                         "items": [], "next_offset": 0}))
        with self.assertRaises(ProtocolError):
            list(self.client.graphs())


class TransportTests(unittest.TestCase):
    def exchange(self, reply, timeout=1.0, delay=0):
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as listener:
            listener.bind(("127.0.0.1", 0))
            listener.listen(1)
            listener.settimeout(2)
            port = listener.getsockname()[1]
            observed = []

            def serve():
                try:
                    with listener.accept()[0] as peer:
                        peer.settimeout(1)
                        data = b""
                        while b"\r\n\r\n" not in data:
                            chunk = peer.recv(4096)
                            if not chunk:
                                return
                            data += chunk
                        observed.append(data)
                        for part in reply:
                            if delay:
                                time.sleep(delay)
                            peer.sendall(part)
                except OSError:
                    pass

            worker = threading.Thread(target=serve)
            worker.start()
            try:
                result = Transport(port, TOKEN, timeout).request("GET", "/v2/capabilities")
                self.assertIn(b"Authorization: Bearer " + TOKEN.encode(), observed[0])
                self.assertIn(("Host: 127.0.0.1:{}".format(port)).encode(), observed[0])
                return result
            finally:
                worker.join(3)
                self.assertFalse(worker.is_alive())

    @staticmethod
    def reply(body, extra=b"", length=None):
        return (b"HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
                b"Connection: close\r\nContent-Length: " +
                str(len(body) if length is None else length).encode() + b"\r\n" +
                extra + b"\r\n" + body)

    def test_fragmented(self):
        data = self.reply(b'{"ok":true}')
        self.assertEqual(self.exchange([data[:12], data[12:-3], data[-3:]]),
                         (200, {"ok": True}))

    def test_invalid_framing_and_json(self):
        for data in (
            self.reply(b'{}', b"Content-Length: 2\r\n"),
            self.reply(b'{}', b"Transfer-Encoding: chunked\r\n"),
            self.reply(b'{}', length=61441),
            self.reply(b'{"x":1,"x":2}'),
            self.reply(b'{"x":1e999}'),
            self.reply(b'{"x":"\\ud800"}'),
        ):
            with self.subTest(data=data), self.assertRaises(ProtocolError):
                self.exchange([data])

    def test_truncated(self):
        with self.assertRaises(TransportError):
            self.exchange([self.reply(b'{}', length=5)])

    def test_absolute_deadline(self):
        data = self.reply(b'{}')
        with self.assertRaises(TransportError):
            self.exchange([data[i:i+1] for i in range(len(data))], timeout=0.15, delay=0.04)


if __name__ == "__main__":
    unittest.main()
