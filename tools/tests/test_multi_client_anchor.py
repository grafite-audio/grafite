"""Bounded observation of optional processing-clock snapshots."""

from dataclasses import dataclass
from pathlib import Path
import sys
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "python"))
sys.path.insert(0, str(ROOT / "examples/multi_client"))

import effect_controller


@dataclass
class Http:
    accept_errors: int = 0


def status(frame, **changes):
    values = dict(generation="test", clock_epoch=1, backend="null",
                  graph_count=2, sample_rate=48000, max_block=512,
                  host_mute=SimpleNamespace(requested_muted=False,
                                            completed_muted=False,
                                            pending=False),
                  clock_anchor_frame=frame, http=Http())
    values.update(changes)
    return SimpleNamespace(**values)


class AnchorTest(unittest.TestCase):
    def setUp(self):
        self.client = Mock()
        self.client.capabilities = SimpleNamespace(
            generation="test", clock_epoch=1, sample_rate=48000, max_block=512)
        effect_controller.TRACE.clear()
        sleep = patch.object(effect_controller.time, "sleep")
        self.sleep = sleep.start()
        self.addCleanup(sleep.stop)

    def test_zero_frame_is_valid(self):
        self.client.status.return_value = status(0)
        self.assertEqual(effect_controller.anchor(self.client), 0)
        self.assertEqual(self.client.status.call_count, 1)
        self.sleep.assert_not_called()

    def test_missing_observation_then_valid(self):
        self.client.status.side_effect = [status(None), status(None), status(512)]
        self.assertEqual(effect_controller.anchor(self.client), 512)
        self.assertEqual(self.client.status.call_count, 3)
        self.assertEqual(self.sleep.call_count, 2)
        self.assertEqual([x["frame"] for x in effect_controller.TRACE],
                         [None, None, 512])

    def test_missing_observation_is_bounded(self):
        self.client.status.return_value = status(None)
        with self.assertRaisesRegex(RuntimeError, "clock anchor unavailable"):
            effect_controller.anchor(self.client)
        self.assertEqual(self.client.status.call_count, 4)
        self.assertEqual(self.sleep.call_count, 3)

    def test_invalid_identity_is_not_retried(self):
        self.client.status.side_effect = [status(None), status(None, clock_epoch=2)]
        with self.assertRaisesRegex(RuntimeError, "unexpected daemon status"):
            effect_controller.anchor(self.client)
        self.assertEqual(self.client.status.call_count, 2)
        self.assertEqual(self.sleep.call_count, 1)

    def test_transport_failure_is_not_retried(self):
        self.client.status.side_effect = [status(None), RuntimeError("transport")]
        with self.assertRaisesRegex(RuntimeError, "transport"):
            effect_controller.anchor(self.client)
        self.assertEqual(self.client.status.call_count, 2)
        self.assertEqual(self.sleep.call_count, 1)
