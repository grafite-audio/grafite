"""Unit tests for the independent instrument controller (no DSP import)."""
from dataclasses import dataclass, replace
from pathlib import Path
import sys
from types import SimpleNamespace
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "python"))
sys.path.insert(0, str(ROOT / "examples/instruments/subtractive"))

from grafite_client import (
    Bus, Graph, Indeterminate, Midi, Module, Mute, Operation, Parameter,
    ParameterChoice, ParameterPage, Queue, Queued, Receipt, Rejected, Scalar, Schedule,
    SessionIdentity, TransportError, UncertainSubmission,
)
from controller import CONTROLS, InstrumentController

sys.path.insert(0, str(Path(__file__).resolve().parent))
from subtractive_controller_daemon import (CAPACITY, measurement_window,
                                           next_phase_frame, observe_clock_anchor,
                                           wait_for_frame)


class Stream:
    def __init__(self):
        self.commands = []
        self.pending = False
        self.faulted = False
        self.closed = False
        self.abandoned = False
        self.next_outcome = None

    def submit(self, command):
        if self.pending or self.faulted or self.closed:
            raise RuntimeError("unavailable stream")
        self.commands.append(command)
        outcome = self.next_outcome
        self.next_outcome = None
        if isinstance(outcome, Exception):
            self.pending = True
            raise outcome
        if outcome is None:
            outcome = Operation(1) if isinstance(command, Mute) else Queued(1, 1024, 0)
        self.faulted = isinstance(outcome, Indeterminate)
        return Receipt("generation", 1, len(self.commands), False, outcome)

    def close(self):
        self.closed = True

    def abandon(self):
        self.abandoned = True


@dataclass(frozen=True)
class BackendStatus:
    backend: str


class FakeClient:
    def __init__(self):
        self.capabilities = SimpleNamespace(
            state_polling=True, command_types=("parameter", "midi", "mute"),
            scheduling=("arrival", "absolute_frame"))
        self.identity = SessionIdentity("generation", "subtractive", None, 2)
        self.backend = "null"
        self.bus = Bus("main", "voice", "mono", "output", 1)
        self.input_bus = Bus("external", "voice", "external", "input", 1)
        self.stream = Stream()
        self.opens = 0
        self.open_error = None
        # Independent receiver domains, not generated from the UI ranges.
        bounds = {"gain": (0, 4), "cutoff": (5, 20000), "resonance": (0, 6),
                  "drive": (0.25, 8),
                  "depth": (0, 12000), "attack": (0, 60), "decay": (0, 60),
                  "release": (0, 60), "sustain": (0, 1)}
        targets = [(f"{kind}{i}", "gain") for i in (1, 2, 3)
                   for kind in ("tune", "level")]
        targets += [("filter", "cutoff"), ("filter", "resonance"),
                    ("filter", "drive"), ("contour", "depth"),
                    ("master", "gain"), ("noise_level", "gain"),
                    ("external_level", "gain"), ("feedback_level", "gain")]
        targets += [(env, stage) for env in ("filter_env", "amp_env")
                    for stage in ("attack", "decay", "sustain", "release")]
        self.scalars = [Scalar(inp, key, None, None, *bounds[key],
                               0.5, 0.5, None, True) for inp, key in targets]
        self.scalars.append(Scalar("release_mode", "mode", None, None,
            0, 2, 0, 0, None, True, tuple(ParameterChoice(i, k)
                for i, k in enumerate(("independent", "off", "decay")))))
        targets.append(("release_mode", "mode"))
        choices = tuple(ParameterChoice(i, key) for i, key in enumerate((
            "sine", "triangle", "saw", "square", "reverse_saw",
            "wide_pulse", "narrow_pulse", "triangle_saw")))
        self.scalars.extend(Scalar(f"osc{i}", "waveform", None, None,
                                   0, 7, default, default, None, True, choices)
                            for i, default in enumerate((2, 2, 3), 1))
        targets += [(f"osc{i}", "waveform") for i in (1, 2, 3)]
        switches = (ParameterChoice(0, "off"), ParameterChoice(1, "on"))
        for inp, default in (("enable1", 1), ("enable2", 1), ("enable3", 1),
                             ("enable_noise", 0), ("enable_external", 0),
                             ("enable_feedback", 0)):
            self.scalars.append(Scalar(inp, "enabled", None, None, 0, 1,
                                       default, default, None, True, switches))
            targets.append((inp, "enabled"))
        self.scalars.append(Scalar("noise", "color", None, None, 0, 1, 0, 0,
                                   None, True, (ParameterChoice(0, "white"),
                                                ParameterChoice(1, "pink"))))
        targets.append(("noise", "color"))
        self.scalars.extend((
            Scalar("osc3_frequency", "mode", None, None, 0, 1, 0, 0, None, True,
                   (ParameterChoice(0, "follow"), ParameterChoice(1, "fixed"))),
            Scalar("osc3_frequency", "frequency", None, None, 0.1, 20000,
                   440, 440, None, True),
            Scalar("osc3_frequency", "range", None, None, 0, 1, 0, 0, None, True,
                   (ParameterChoice(0, "normal"), ParameterChoice(1, "low")))))
        targets.extend(("osc3_frequency", k) for k in ("mode", "frequency", "range"))
        self.scalars.append(Scalar("mod_mix", "mix", None, None, 0, 1, 0, 0,
                                   None, True))
        targets.append(("mod_mix", "mix"))
        for i in (1, 2):
            depth, enabled = f"pitch_mod_depth{i}", f"pitch_mod_enable{i}"
            self.scalars.extend((
                Scalar(depth, "depth", None, None, 0, 12, 2, 2, None, True),
                Scalar(enabled, "enabled", None, None, 0, 1, 0, 0,
                       None, True, switches)))
            targets.extend(((depth, "depth"), (enabled, "enabled")))
        self.scalars.extend((
            Scalar("filter_mod_depth", "depth", None, None, 0, 4, 1, 1, None, True),
            Scalar("filter_mod_enable", "enabled", None, None, 0, 1, 0, 0,
                   None, True, switches),
            Scalar("filter_tracking", "depth", None, None, 0, 1, 0, 0, None, True)))
        targets.extend((("filter_mod_depth", "depth"), ("filter_mod_enable", "enabled"),
                        ("filter_tracking", "depth")))
        ranges = tuple(ParameterChoice(i, key) for i, key in enumerate((
            "down_3", "down_2", "down_1", "unison", "up_1", "up_2")))
        for i in (1, 2, 3):
            self.scalars.extend((
                Scalar(f"pitch{i}", "range", None, None, 0, 5, 3, 3, None, True, ranges),
                Scalar(f"pitch{i}", "cents", None, None, -100, 100, 0, 0, None, True)))
            targets += [(f"pitch{i}", "range"), (f"pitch{i}", "cents")]
        self.scalars.append(Scalar("master_pitch", "cents", None, None,
                                   -100, 100, 0, 0, None, True))
        targets += [("master_pitch", "cents")]
        priorities = tuple(ParameterChoice(i, k) for i, k in enumerate(("last", "low", "high")))
        modes = tuple(ParameterChoice(i, k) for i, k in enumerate(("legato", "always")))
        triggers = tuple(ParameterChoice(i, k) for i, k in enumerate(("legato", "note_on", "selection")))
        self.scalars.extend((
            Scalar("articulation", "glide", None, None, 0, 5, 0, 0, None, True),
            Scalar("articulation", "priority", None, None, 0, 2, 0, 0, None, True, priorities),
            Scalar("articulation", "glide_mode", None, None, 0, 1, 0, 0, None, True, modes),
            Scalar("articulation", "retrigger", None, None, 0, 2, 0, 0, None, True, triggers)))
        targets += [("articulation", k) for k in ("glide", "priority", "glide_mode", "retrigger")]
        self.queue_items = [Queue("keyboard", "voice", "midi", "raw_midi",
                                  "service", 256, True, False, True, True, ())]
        self.queue_items += [
            Queue(inp + "_control", "voice", inp, "parameter", "service",
                  64, False, True, False, True, ())
            for inp in sorted({inp for inp, _ in targets})
        ]

    def session(self):
        return self.identity

    def graphs(self):
        return [SimpleNamespace(items=(Graph("voice", None),))]

    def buses(self):
        return [SimpleNamespace(items=(self.bus, self.input_bus))]

    def status(self):
        return BackendStatus(self.backend)

    def modules(self, graph):
        return [SimpleNamespace(items=(Module("notes", False),))]

    def queues(self):
        return [SimpleNamespace(items=tuple(self.queue_items))]

    def parameters(self, graph, limit=16):
        n = len(self.scalars)
        if limit >= n:
            return [ParameterPage("generation", 0, n, tuple(self.scalars),
                                  None, 10, 1024)]
        return [ParameterPage("generation", 0, n, tuple(self.scalars[:16]), 16,
                              10, 1024),
                ParameterPage("generation", 16, n, tuple(self.scalars[16:]), None,
                              11, 1536)]

    def arrival(self):
        return Schedule(1)

    def at_frame(self, frame):
        return Schedule(1, frame)

    def open_stream(self):
        self.opens += 1
        if self.open_error is not None:
            raise self.open_error
        return self.stream


class ControllerTests(unittest.TestCase):
    def setUp(self):
        self.client = FakeClient()
        self.controller = InstrumentController(self.client)

    def test_all_controls(self):
        self.assertEqual(len(CONTROLS), 55)
        self.assertEqual({(s.input, s.key) for s in CONTROLS},
                         {(p.input, p.key) for p in self.client.scalars})
        for spec in CONTROLS:
            for value in (spec.minimum, spec.maximum):
                receipt = self.controller.set(spec.name, value)
                cmd = self.client.stream.commands[-1]
                self.assertIsInstance(receipt.outcome, Queued)
                self.assertEqual((cmd.graph, cmd.input, cmd.key),
                                 ("voice", spec.input, spec.key))
                if spec.choices:
                    self.assertEqual(spec.decode(cmd.value), spec.choices[int(value)])
                else:
                    self.assertAlmostEqual(spec.decode(cmd.value), value)
        self.assertEqual(self.client.opens, 1)

    def test_musical_mapping(self):
        self.controller.tune(2, 0, 7, frame=4000)
        self.assertEqual(self.client.stream.commands[-1],
                         Parameter("voice", "tune2", "gain",
                                   2 ** (0.07 / 12), Schedule(1, 4000)))
        self.controller.set("osc3.level", 25)
        self.assertEqual(self.client.stream.commands[-1].value, 0.25)
        self.controller.set("amp_env.sustain", 75)
        self.assertEqual(self.client.stream.commands[-1].value, 0.75)

    def test_waveform_mapping_and_discovery(self):
        self.controller.waveform(2, "narrow_pulse", frame=4000)
        self.assertEqual(self.client.stream.commands[-1],
                         Parameter("voice", "osc2", "waveform", 6, Schedule(1, 4000)))
        self.controller.set("osc3.waveform", 4)
        self.assertEqual(self.client.stream.commands[-1].value, 4)
        value = next(v for page in self.controller.state() for v in page["values"]
                     if v["name"] == "osc2.waveform")
        self.assertEqual(value["requested"], "saw")
        self.assertEqual(value["requested_raw"], 2)
        i = next(i for i, p in enumerate(self.client.scalars)
                 if p.input == "osc3" and p.key == "waveform")
        self.client.scalars[i] = replace(self.client.scalars[i], choices=())
        with self.assertRaisesRegex(RuntimeError, "incompatible choices"):
            InstrumentController(self.client)

    def test_range_and_fine(self):
        self.controller.range(3, 16, frame=4000)
        self.assertEqual(self.client.stream.commands[-1],
                         Parameter("voice", "pitch3", "range", 2, Schedule(1, 4000)))
        self.controller.fine(2, -7.5)
        self.assertEqual(self.client.stream.commands[-1].value, -7.5)
        self.controller.set("master.tune", 100)
        self.assertEqual(self.client.stream.commands[-1].input, "master_pitch")
        for args in ((1, 3), (0, 8), (1, True)):
            with self.assertRaises(ValueError):
                self.controller.range(*args)

    def test_articulation_controls(self):
        self.controller.set("keyboard.priority", "high", frame=4000)
        self.assertEqual(self.client.stream.commands[-1],
                         Parameter("voice", "articulation", "priority", 2, Schedule(1, 4000)))
        self.controller.set("keyboard.glide_mode", "always")
        self.assertEqual(self.client.stream.commands[-1].value, 1)
        self.controller.set("keyboard.retrigger", "selection")
        self.assertEqual(self.client.stream.commands[-1].value, 2)
        self.controller.set("keyboard.glide", 0.125)
        self.assertEqual(self.client.stream.commands[-1].value, 0.125)
        for name, value in (("keyboard.priority", 1.5), ("keyboard.glide_mode", "bad"),
                            ("keyboard.glide", -0.01), ("keyboard.glide", 5.01),
                            ("keyboard.retrigger", "invalid"), ("keyboard.retrigger", 0.5)):
            with self.assertRaises(ValueError):
                self.controller.set(name, value)

    def test_source_controls(self):
        self.controller.set("osc3.enabled", "off", frame=4000)
        self.assertEqual(self.client.stream.commands[-1],
                         Parameter("voice", "enable3", "enabled", 0, Schedule(1, 4000)))
        self.controller.set("noise.level", 75)
        self.assertEqual(self.client.stream.commands[-1].value, 0.75)
        self.controller.set("noise.color", "pink")
        self.assertEqual(self.client.stream.commands[-1].value, 1)
        self.controller.set("noise.enabled", "on")
        self.assertEqual(self.client.stream.commands[-1].value, 1)
        for name, value in (("noise.color", "blue"), ("noise.enabled", 0.5),
                            ("osc1.enabled", 2), ("noise.level", 101)):
            with self.assertRaises(ValueError):
                self.controller.set(name, value)

    def test_external_controls(self):
        self.controller.set("external.level", 75)
        self.assertEqual(self.client.stream.commands[-1].value, 0.75)
        self.controller.set("external.enabled", "on")
        self.assertEqual(self.client.stream.commands[-1].value, 1)
        for name, value in (("external.level", 101), ("external.enabled", 0.5)):
            with self.assertRaises(ValueError):
                self.controller.set(name, value)
        self.client.input_bus = replace(self.client.input_bus, channels=2)
        with self.assertRaisesRegex(RuntimeError, "logical external input"):
            InstrumentController(self.client)

    def test_feedback_controls(self):
        self.controller.set("feedback.level", 4, frame=4000)
        self.assertEqual(self.client.stream.commands[-1],
                         Parameter("voice", "feedback_level", "gain", 4,
                                   Schedule(1, 4000)))
        self.controller.set("feedback.enabled", "on")
        self.assertEqual(self.client.stream.commands[-1].value, 1)
        for name, value in (("feedback.level", 4.01), ("feedback.level", -1),
                            ("feedback.enabled", 0.5)):
            with self.assertRaises(ValueError):
                self.controller.set(name, value)
        legacy = FakeClient()
        legacy.scalars = [p for p in legacy.scalars if p.input != "feedback_level"]
        with self.assertRaisesRegex(RuntimeError, "feedback.level"):
            InstrumentController(legacy)
        self.assertEqual(legacy.opens, 0)

    def test_independent_frequency(self):
        for name, value, key, raw in (
                ("osc3.frequency_mode", "fixed", "mode", 1),
                ("osc3.frequency", 640, "frequency", 640),
                ("osc3.frequency_range", "low", "range", 1)):
            self.controller.set(name, value, frame=4000)
            self.assertEqual(self.client.stream.commands[-1],
                             Parameter("voice", "osc3_frequency", key, raw,
                                       Schedule(1, 4000)))
        for name, value in (("osc3.frequency_mode", 0.5),
                            ("osc3.frequency_range", "bad"),
                            ("osc3.frequency", 0), ("osc3.frequency", 20001)):
            with self.assertRaises(ValueError):
                self.controller.set(name, value)

    def test_modulation_controls(self):
        for name, value, inp, key, raw in (
                ("modulation.mix", 25, "mod_mix", "mix", 0.25),
                ("osc1.modulation_depth", 7.5, "pitch_mod_depth1", "depth", 7.5),
                ("osc2.modulation_enabled", "on", "pitch_mod_enable2", "enabled", 1)):
            self.controller.set(name, value, frame=4000)
            self.assertEqual(self.client.stream.commands[-1],
                             Parameter("voice", inp, key, raw, Schedule(1, 4000)))
        self.controller.modulation_wheel(64, frame=5000)
        self.assertEqual(self.client.stream.commands[-1],
                         Midi("keyboard", (176, 1, 64), Schedule(1, 5000)))
        for value in (-1, 128, True, 1.5):
            with self.assertRaises(ValueError):
                self.controller.modulation_wheel(value)
        for name, value in (("modulation.mix", 101), ("osc1.modulation_depth", 12.1),
                            ("osc2.modulation_enabled", 0.5)):
            with self.assertRaises(ValueError):
                self.controller.set(name, value)

    def test_shared_release_mode(self):
        for value, raw in (("independent", 0), ("off", 1), ("decay", 2)):
            self.controller.set("contour.release_mode", value, frame=4000)
            self.assertEqual(self.client.stream.commands[-1],
                             Parameter("voice", "release_mode", "mode", raw,
                                       Schedule(1, 4000)))
        for value in (0.5, 3, "invalid"):
            with self.assertRaises(ValueError):
                self.controller.set("contour.release_mode", value)

    def test_ladder_controls(self):
        for name, value, key, raw in (
                ("filter.resonance", 0, "resonance", 0),
                ("filter.resonance", 25, "resonance", 1.5),
                ("filter.resonance", 50, "resonance", 3),
                ("filter.resonance", 100, "resonance", 6),
                ("filter.drive", 0.25, "drive", 0.25),
                ("filter.drive", 4, "drive", 4)):
            self.controller.set(name, value, frame=4000)
            self.assertEqual(self.client.stream.commands[-1],
                             Parameter("voice", "filter", key, raw,
                                       Schedule(1, 4000)))
        self.assertAlmostEqual(next(s for s in CONTROLS
                                   if s.name == "filter.resonance").decode(4),
                               100 * 4 / 6)
        for name, value in (("filter.q", 0.8), ("filter.resonance", -1),
                            ("filter.resonance", 101), ("filter.drive", 0),
                            ("filter.drive", 8.01)):
            with self.assertRaises(ValueError):
                self.controller.set(name, value)

    def test_filter_modulation_controls(self):
        for name, value, inp, key, raw in (
                ("filter.modulation_depth", 2.5, "filter_mod_depth", "depth", 2.5),
                ("filter.modulation_enabled", "on", "filter_mod_enable", "enabled", 1),
                ("filter.keyboard_tracking", 50, "filter_tracking", "depth", 0.5)):
            self.controller.set(name, value, frame=4000)
            self.assertEqual(self.client.stream.commands[-1],
                             Parameter("voice", inp, key, raw, Schedule(1, 4000)))
        for name, value in (("filter.modulation_depth", 4.1),
                            ("filter.modulation_enabled", 0.5),
                            ("filter.keyboard_tracking", 101)):
            with self.assertRaises(ValueError):
                self.controller.set(name, value)

    def test_invalid_before_stream(self):
        for name, value in (("osc1.tune", -37), ("osc2.tune", 25),
                            ("osc1.level", 101), ("master.gain", 0.81),
                            ("filter.resonance", 100.1), ("filter.cutoff", float("nan")),
                            ("filter.contour", float("inf")),
                            ("amp_env.attack", True), ("waveform", 1),
                            ("osc1.waveform", 2.5), ("osc2.waveform", 8),
                            ("osc3.waveform", "invalid"), ("osc1.range", 2.5),
                            ("osc2.fine", -101), ("master.tune", 101)):
            with self.assertRaises(ValueError):
                self.controller.set(name, value)
        for args in ((0, 0, 0), (1, 24, 1), (2, 0, 100)):
            with self.assertRaises(ValueError):
                self.controller.tune(*args)
        with self.assertRaises(ValueError):
            self.controller.note_on(128)
        with self.assertRaises(ValueError):
            self.controller.note_on(69, 0)
        with self.assertRaises(ValueError):
            self.controller.bend(16384)
        self.assertEqual(self.client.opens, 0)

    def test_midi_and_mute(self):
        c = self.controller
        c.note_on(69)
        c.note_off(69)
        c.bend(8192)
        c.sustain(True)
        c.sustain(False)
        c.all_notes_off()
        c.kill()
        c.mute(True)
        expected = [(144, 69, 100), (128, 69, 0), (224, 0, 64),
                    (176, 64, 127), (176, 64, 0), (176, 123, 0), (176, 120, 0)]
        self.assertEqual(self.client.stream.commands[:-1],
                         [Midi("keyboard", data, Schedule(1)) for data in expected])
        self.assertEqual(self.client.stream.commands[-1], Mute(True))
        self.assertTrue(c.close())
        self.assertTrue(self.client.stream.closed)
        self.assertEqual(len(self.client.stream.commands), 8)
        with self.assertRaises(RuntimeError):
            c.note_on(69)

    def test_native_midi_still_allows_parameters(self):
        self.client.queue_items[0] = replace(
            self.client.queue_items[0], source="native_midi", midi_writable=False)
        c = InstrumentController(self.client)
        with self.assertRaises(ValueError):
            c.note_on(69)
        self.assertEqual(self.client.opens, 0)
        c.set("master.gain", 0.08)
        self.assertEqual(self.client.opens, 1)

    def test_logical_output_independent_of_backend(self):
        for backend in ("null", "coreaudio", "alsa"):
            self.client.backend = backend
            c = InstrumentController(self.client)
            status = c.playback_status()
            self.assertEqual(status["status"]["backend"], backend)
            self.assertEqual(status["logical_output"]["channels"], 1)
            self.assertEqual(status["logical_input"]["channels"], 1)
        self.client.bus = replace(self.client.bus, channels=2)
        with self.assertRaisesRegex(RuntimeError, "logical mono output"):
            InstrumentController(self.client)
        self.assertEqual(self.client.opens, 0)

    def test_discovery_rejections(self):
        self.client.identity = replace(self.client.identity, id="other")
        with self.assertRaises(RuntimeError):
            InstrumentController(self.client)
        self.client.identity = replace(self.client.identity, id="subtractive")
        self.client.scalars[0] = replace(self.client.scalars[0], maximum=2)
        with self.assertRaises(RuntimeError):
            InstrumentController(self.client)
        self.client.scalars[0] = replace(self.client.scalars[0], maximum=4)
        self.client.queue_items.pop()
        with self.assertRaises(RuntimeError):
            InstrumentController(self.client)
        self.assertEqual(self.client.opens, 0)

    def test_state_is_paged_and_raw_is_preserved(self):
        self.client.scalars[0] = replace(self.client.scalars[0], requested=0)
        pages = self.controller.state()
        self.assertEqual([p["applied_sequence"] for p in pages], [10, 11])
        value = next(v for p in pages for v in p["values"] if v["name"] == "osc1.tune")
        self.assertIsNone(value["requested"])
        self.assertEqual(value["requested_raw"], 0)
        self.assertIsNone(value["applied"])
        self.assertEqual(self.client.opens, 0)

    def test_uncertain_and_rejected(self):
        stream = self.client.stream
        stream.next_outcome = Rejected("queue_full")
        self.assertEqual(self.controller.set("master.gain", 0.1).outcome,
                         Rejected("queue_full"))
        stream.next_outcome = UncertainSubmission("lost response")
        with self.assertRaises(UncertainSubmission):
            self.controller.note_on(69)
        with self.assertRaises(RuntimeError):
            self.controller.note_off(69)
        self.assertFalse(self.controller.close())
        self.assertTrue(stream.abandoned)
        self.assertFalse(self.controller.close())
        self.assertEqual(len(stream.commands), 2)
        self.assertEqual(self.client.opens, 1)

    def test_failed_registration_is_not_repeated(self):
        self.client.open_error = TransportError("lost registration")
        with self.assertRaises(TransportError):
            self.controller.set("master.gain", 0.1)
        with self.assertRaises(RuntimeError):
            self.controller.set("master.gain", 0.1)
        self.assertEqual(self.client.opens, 1)
        self.assertFalse(self.controller.close())
        self.assertFalse(self.controller.close())

    def test_indeterminate_is_not_success(self):
        self.client.stream.next_outcome = Indeterminate("admission_indeterminate")
        receipt = self.controller.note_on(69)
        self.assertIsInstance(receipt.outcome, Indeterminate)
        self.assertFalse(self.controller.close())
        self.assertTrue(self.client.stream.abandoned)


class MeasurementWindowTests(unittest.TestCase):
    def test_phase_frame_respects_pending_window_and_original_margin(self):
        self.assertEqual(next_phase_frame(100, 24000), 24100)
        self.assertEqual(next_phase_frame(100, 24000, 30000), 30000)
        self.assertEqual(next_phase_frame(100, 24000, 12000), 24100)
        self.assertEqual(next_phase_frame(100, 72000, 30000), 72100)

    def test_stationary_window_retains_coherent_cycles(self):
        for hz in (220, 440, 640, 880):
            frames = measurement_window(hz)
            self.assertEqual(frames, 12000)
            self.assertEqual((frames * hz) % 48000, 0)
        self.assertEqual(measurement_window(None), 12000)
        bent = 440 * 2 ** (2 / 12)
        self.assertGreater(measurement_window(bent) * bent / 48000, 120)

    def test_variable_sources_retain_half_second(self):
        for name in ("noise", "low_frequency", "pitch_modulation",
                     "filter_modulation"):
            self.assertEqual(measurement_window(name), 24000)


class ClockAnchorTests(unittest.TestCase):
    def setUp(self):
        self.elapsed = 0.0
        self.calls = 0
        self.caps = SimpleNamespace(generation="test", clock_epoch=1,
                                    sample_rate=48000, max_block=512)
        self.mute = SimpleNamespace(pending=False, requested_muted=False,
                                    completed_muted=False)

    def now(self):
        return self.elapsed

    def sleep(self, seconds):
        self.elapsed += seconds

    def status(self, frame, **changes):
        status = dict(generation="test", clock_epoch=1, backend="null",
                      graph_count=1, sample_rate=48000, max_block=512,
                      host_mute=self.mute, clock_anchor_frame=frame)
        status.update(changes)
        return SimpleNamespace(**status)

    def observe(self, values, deadline=1):
        observations = iter(values)

        def read():
            self.calls += 1
            value = next(observations)
            if isinstance(value, Exception):
                raise value
            return value

        return observe_clock_anchor(read, self.caps, deadline,
                                    now=self.now, sleep=self.sleep)

    def test_zero_frame_is_a_valid_observation(self):
        self.assertEqual(self.observe([self.status(0)]), 0)
        self.assertEqual(self.calls, 1)
        self.assertEqual(self.elapsed, 0)

    def test_missing_observations_can_recover(self):
        self.assertEqual(self.observe([self.status(None)] * 3 +
                                      [self.status(512)]), 512)
        self.assertEqual(self.calls, 4)
        self.assertAlmostEqual(self.elapsed, 0.006)

    def test_missing_observation_budget_is_bounded(self):
        with self.assertRaisesRegex(RuntimeError, "anchor unavailable"):
            self.observe([self.status(None)] * 4)
        self.assertEqual(self.calls, 4)
        self.assertAlmostEqual(self.elapsed, 0.006)

    def test_invalid_runtime_state_is_not_polled(self):
        for changes in (dict(generation="stale"), dict(clock_epoch=2),
                        dict(backend="native"), dict(graph_count=2),
                        dict(sample_rate=44100), dict(max_block=64),
                        dict(host_mute=SimpleNamespace(
                            pending=True, requested_muted=False,
                            completed_muted=False)),
                        dict(host_mute=SimpleNamespace(
                            pending=False, requested_muted=True,
                            completed_muted=True))):
            with self.subTest(changes=changes):
                self.calls = 0
                self.elapsed = 0
                with self.assertRaisesRegex(RuntimeError, "runtime state"):
                    self.observe([self.status(None),
                                  self.status(None, **changes)])
                self.assertEqual(self.calls, 2)
                self.assertAlmostEqual(self.elapsed, 0.002)

    def test_capture_budget_is_checked(self):
        for frame in (-1, CAPACITY):
            with self.subTest(frame=frame):
                self.calls = 0
                with self.assertRaisesRegex(RuntimeError, "capture budget"):
                    self.observe([self.status(frame)])
                self.assertEqual(self.calls, 1)

    def test_transport_failure_is_not_retried(self):
        with self.assertRaisesRegex(TransportError, "lost read"):
            self.observe([self.status(None), TransportError("lost read")])
        self.assertEqual(self.calls, 2)

    def test_absolute_deadline_prevents_another_observation(self):
        with self.assertRaisesRegex(RuntimeError, "overall experiment deadline"):
            self.observe([self.status(None)], deadline=0.001)
        self.assertEqual(self.calls, 1)
        self.assertAlmostEqual(self.elapsed, 0.001)

    def test_response_after_deadline_is_not_accepted(self):
        def read():
            self.elapsed = 2
            return self.status(512)

        with self.assertRaisesRegex(RuntimeError, "overall experiment deadline"):
            observe_clock_anchor(read, self.caps, 1,
                                 now=self.now, sleep=self.sleep)


class ClockWaitTests(unittest.TestCase):
    def setUp(self):
        self.elapsed = 0.0

    def now(self):
        return self.elapsed

    def sleep(self, seconds):
        self.elapsed += seconds

    def wait(self, read, target, deadline):
        return wait_for_frame(read, target, deadline,
                              now=self.now, sleep=self.sleep)

    def test_slow_progress_can_exceed_ten_seconds(self):
        first, last = self.wait(lambda: int(self.elapsed) * 512,
                                12 * 512, 20)
        self.assertEqual(first[1], 0)
        self.assertEqual(last[1], 12 * 512)
        self.assertGreater(last[0] - first[0], 10)

    def test_stalled_clock_is_rejected(self):
        with self.assertRaisesRegex(RuntimeError, "clock no progress"):
            self.wait(lambda: 0, 512, 30)
        self.assertGreaterEqual(self.elapsed, 10)
        self.assertLess(self.elapsed, 10.1)

    def test_overall_deadline_is_not_extended_by_progress(self):
        with self.assertRaisesRegex(RuntimeError, "overall experiment deadline"):
            self.wait(lambda: int(self.elapsed * 1000), 100000, 2)

    def test_regression_is_rejected(self):
        values = iter((1024, 512))
        with self.assertRaisesRegex(RuntimeError, "clock regressed"):
            self.wait(lambda: next(values), 2048, 20)

    def test_transport_failure_is_not_retried(self):
        calls = []

        def read():
            calls.append(1)
            raise TransportError("test response lost")

        with self.assertRaisesRegex(TransportError, "test response lost"):
            self.wait(read, 512, 20)
        self.assertEqual(len(calls), 1)


if __name__ == "__main__":
    unittest.main()
