"""Independent subtractive instrument controller using the public SDK.

The controller owns a sequenced client stream, not the daemon or its notes.
Use one caller; do not invoke synchronous operations from an audio callback.
"""
import argparse
from dataclasses import asdict, dataclass
import json
import math
import os
import shlex
import sys

from grafite_client import (
    Client, Indeterminate, Midi, Mute, Parameter, Rejected,
)

GRAPH = "voice"
KEYBOARD = "keyboard"
WAVEFORMS = ("sine", "triangle", "saw", "square", "reverse_saw",
             "wide_pulse", "narrow_pulse", "triangle_saw")
RANGES = ("down_3", "down_2", "down_1", "unison", "up_1", "up_2")
RANGE_FEET = (64, 32, 16, 8, 4, 2)
PRIORITIES = ("last", "low", "high")
GLIDE_MODES = ("legato", "always")
RETRIGGER_MODES = ("legato", "note_on", "selection")
ENABLE_MODES = ("off", "on")
NOISE_COLORS = ("white", "pink")


@dataclass(frozen=True)
class Control:
    name: str
    input: str
    key: str
    unit: str
    minimum: float
    maximum: float
    choices: tuple = ()

    def encode(self, value):
        if self.choices and isinstance(value, str):
            if value not in self.choices:
                raise ValueError(f"{self.name}: expected one of {self.choices}")
            return float(self.choices.index(value))
        if (type(value) not in (int, float)
                or not self.minimum <= value <= self.maximum):
            raise ValueError(f"{self.name}: expected {self.minimum}.."
                             f"{self.maximum} {self.unit}")
        if self.choices and value not in range(len(self.choices)):
            raise ValueError(f"{self.name}: expected an exact choice code")
        if self.unit == "semitones":
            return 2.0 ** (value / 12.0)
        if self.unit == "resonance_percent":
            return 6.0 * (value / 100.0)
        if self.unit == "percent":
            return value / 100.0
        return float(value)

    def decode(self, value):
        # Preserve the raw observation separately. Another client can set
        # generic values outside our application domain (including ratio 0).
        if value is None:
            return None
        if self.choices:
            return self.choices[int(value)] if value in range(len(self.choices)) else None
        if self.unit == "semitones":
            return 12.0 * math.log2(value) if value > 0 else None
        if self.unit == "resonance_percent":
            return (value / 6.0) * 100.0
        if self.unit == "percent":
            return value * 100.0
        return value


def _controls():
    for i in range(1, 4):
        yield Control(f"osc{i}.tune", f"tune{i}", "gain",
                      "semitones", -36, 24)
        yield Control(f"osc{i}.level", f"level{i}", "gain",
                      "percent", 0, 100)
        yield Control(f"osc{i}.enabled", f"enable{i}", "enabled",
                      "choice", 0, 1, ENABLE_MODES)
        yield Control(f"osc{i}.waveform", f"osc{i}", "waveform",
                      "choice", 0, len(WAVEFORMS) - 1, WAVEFORMS)
        yield Control(f"osc{i}.range", f"pitch{i}", "range",
                      "choice", 0, len(RANGES) - 1, RANGES)
        yield Control(f"osc{i}.fine", f"pitch{i}", "cents",
                      "cent", -100, 100)
    yield Control("osc3.frequency_mode", "osc3_frequency", "mode", "choice",
                  0, 1, ("follow", "fixed"))
    yield Control("osc3.frequency", "osc3_frequency", "frequency", "Hz", 0.1, 20000)
    yield Control("osc3.frequency_range", "osc3_frequency", "range", "choice",
                  0, 1, ("normal", "low"))
    yield Control("modulation.mix", "mod_mix", "mix", "percent", 0, 100)
    for i in (1, 2):
        yield Control(f"osc{i}.modulation_depth", f"pitch_mod_depth{i}",
                      "depth", "semitones_cv", 0, 12)
        yield Control(f"osc{i}.modulation_enabled", f"pitch_mod_enable{i}",
                      "enabled", "choice", 0, 1, ENABLE_MODES)
    yield Control("noise.level", "noise_level", "gain", "percent", 0, 100)
    yield Control("noise.enabled", "enable_noise", "enabled", "choice", 0, 1,
                  ENABLE_MODES)
    yield Control("external.level", "external_level", "gain", "percent", 0, 100)
    yield Control("external.enabled", "enable_external", "enabled", "choice",
                  0, 1, ENABLE_MODES)
    yield Control("feedback.level", "feedback_level", "gain", "ratio", 0, 4)
    yield Control("feedback.enabled", "enable_feedback", "enabled", "choice",
                  0, 1, ENABLE_MODES)
    yield Control("noise.color", "noise", "color", "choice", 0, 1, NOISE_COLORS)
    yield Control("master.tune", "master_pitch", "cents", "cent", -100, 100)
    yield Control("keyboard.glide", "articulation", "glide", "s", 0, 5)
    yield Control("keyboard.priority", "articulation", "priority",
                  "choice", 0, 2, PRIORITIES)
    yield Control("keyboard.glide_mode", "articulation", "glide_mode",
                  "choice", 0, 1, GLIDE_MODES)
    yield Control("keyboard.retrigger", "articulation", "retrigger",
                  "choice", 0, 2, RETRIGGER_MODES)
    yield Control("filter.cutoff", "filter", "cutoff", "Hz", 20, 18000)
    yield Control("filter.resonance", "filter", "resonance",
                  "resonance_percent", 0, 100)
    yield Control("filter.drive", "filter", "drive", "ratio", 0.25, 8)
    yield Control("filter.contour", "contour", "depth", "Hz", 0, 12000)
    yield Control("filter.modulation_depth", "filter_mod_depth", "depth", "octaves", 0, 4)
    yield Control("filter.modulation_enabled", "filter_mod_enable", "enabled",
                  "choice", 0, 1, ENABLE_MODES)
    yield Control("filter.keyboard_tracking", "filter_tracking", "depth",
                  "percent", 0, 100)
    yield Control("contour.release_mode", "release_mode", "mode", "choice",
                  0, 2, ("independent", "off", "decay"))
    for env in ("filter_env", "amp_env"):
        for stage in ("attack", "decay", "sustain", "release"):
            unit, maximum = ("percent", 100) if stage == "sustain" else ("s", 10)
            yield Control(f"{env}.{stage}", env, stage, unit, 0, maximum)
    yield Control("master.gain", "master", "gain", "ratio", 0, 0.8)


CONTROLS = tuple(_controls())
_BY_NAME = {control.name: control for control in CONTROLS}
MONO_ONLY = frozenset({"articulation", "external_level", "enable_external",
                       "feedback_level", "enable_feedback"})


def controls_for(mode):
    if mode == "mono":
        return CONTROLS
    if mode == "poly":
        return tuple(s for s in CONTROLS if s.input not in MONO_ONLY)
    raise ValueError("Unknown instrument mode")


def target_for(spec, mode):
    if mode == "mono":
        return spec.input, spec.key
    if mode == "poly" and spec.input not in MONO_ONLY:
        return "parameters", ("master_gain" if spec.name == "master.gain"
                              else f"{spec.input}.{spec.key}")
    raise ValueError(f"Control unavailable in {mode}: {spec.name}")


def _items(pages):
    return [item for page in pages for item in page.items]


def _require(condition, message):
    if not condition:
        raise RuntimeError(message)


def _integer(value, minimum, maximum, name):
    if type(value) is not int or not minimum <= value <= maximum:
        raise ValueError(f"{name}: expected integer {minimum}..{maximum}")
    return value


class InstrumentController:
    """Bind the application controls to one negotiated runtime generation."""

    def __init__(self, client):
        self.client = client
        self._stream = None
        self._registration_attempted = False
        self._closed = False
        self._close_clean = False
        session = client.session()
        _require(session.id in ("subtractive", "subtractive_poly")
                 and session.schema_version == 2,
                 "not the subtractive schema-2 session")
        self.instrument_mode = "mono" if session.id == "subtractive" else "poly"
        self.controls = controls_for(self.instrument_mode)
        self._by_target = {target_for(s, self.instrument_mode): s
                           for s in self.controls}
        caps = client.capabilities
        _require(caps.state_polling and "parameter" in caps.command_types
                 and "arrival" in caps.scheduling,
                 "required control capabilities unavailable")
        _require(any(g.id == GRAPH for g in _items(client.graphs())),
                 "missing voice graph")
        all_buses = list(_items(client.buses()))
        buses = [b for b in all_buses if b.direction == "output"]
        _require(len(buses) == 1 and buses[0].id == "main"
                 and buses[0].graph == GRAPH and buses[0].port == "mono"
                 and buses[0].channels == 1, "missing logical mono output")
        self.output_bus = buses[0]
        inputs = [b for b in all_buses if b.direction == "input"]
        if self.instrument_mode == "mono":
            _require(len(inputs) == 1 and inputs[0].id == "external"
                     and inputs[0].graph == GRAPH and inputs[0].port == "external"
                     and inputs[0].channels == 1, "missing logical external input")
            self.input_bus = inputs[0]
            module = "notes"
        else:
            _require(not inputs, "unexpected polyphonic audio input")
            self.input_bus = None
            module = "synth"
        _require(any(m.id == module for m in _items(client.modules(GRAPH))),
                 "missing MIDI note controller")
        queues = {q.id: q for q in _items(client.queues())}
        keyboard = queues.get(KEYBOARD)
        _require(keyboard is not None and keyboard.graph == GRAPH
                 and keyboard.input == "midi" and keyboard.midi,
                 "missing keyboard queue")
        self.midi_writable = (keyboard.midi_writable
                              and keyboard.source in ("service", "merged")
                              and "midi" in caps.command_types)
        self.midi_source = keyboard.source
        self.mute_supported = "mute" in caps.command_types
        scalars = {(p.input, p.key): p
                   for p in _items(client.parameters(GRAPH))}
        for spec in self.controls:
            target_input, target_key = target_for(spec, self.instrument_mode)
            p = scalars.get((target_input, target_key))
            queue = queues.get("parameter_control" if self.instrument_mode == "poly"
                               else target_input + "_control")
            _require(p is not None and p.writable
                     and p.minimum <= spec.encode(spec.minimum)
                     and p.maximum >= spec.encode(spec.maximum),
                     f"incompatible scalar: {spec.name}")
            _require(tuple((c.value, c.key) for c in p.choices) ==
                     tuple(enumerate(spec.choices)),
                     f"incompatible choices: {spec.name}")
            _require(queue is not None and queue.graph == GRAPH
                     and queue.input == target_input and queue.parameter
                     and queue.source == "service",
                     f"incompatible parameter queue: {spec.input}")

    def playback_status(self):
        """Separate the logical bus from the reported backend.

        The wire protocol does not enumerate physical channels or maps.
        Native backend selection is not evidence of audible playback.
        """
        self._check_open()
        return {"status": asdict(self.client.status()),
                "logical_output": asdict(self.output_bus),
                "logical_input": asdict(self.input_bus) if self.input_bus else None,
                "instrument_mode": self.instrument_mode,
                "available_controls": [s.name for s in self.controls],
                "midi_source": self.midi_source,
                "midi_writable": self.midi_writable}

    def state(self, limit=None):
        """Return per-page observations, never a synthesized atomic snapshot."""
        self._check_open()
        pages = []
        source = (self.client.parameters(GRAPH) if limit is None else
                  self.client.parameters(GRAPH, limit=limit))
        for page in source:
            values = []
            for p in page.items:
                spec = self._by_target.get((p.input, p.key))
                if spec is not None:
                    values.append({
                        "name": spec.name, "unit": spec.unit,
                        "requested": spec.decode(p.requested),
                        "applied": spec.decode(p.applied),
                        "requested_raw": p.requested, "applied_raw": p.applied,
                    })
            pages.append({
                "generation": page.generation,
                "offset": page.offset, "total": page.total,
                "applied_sequence": page.applied_sequence,
                "applied_frame_end": page.applied_frame_end,
                "values": values,
            })
        return pages

    def _check_open(self):
        _require(not self._closed, "controller is closed")

    def _submit(self, command):
        self._check_open()
        if self._stream is None:
            _require(not self._registration_attempted,
                     "stream registration unresolved; no implicit renewal")
            # A lost registration response may already have consumed a slot.
            self._registration_attempted = True
            self._stream = self.client.open_stream()
        # The SDK enforces stream order and retains uncertain submissions.
        # Return the original typed receipt, including domain rejection.
        return self._stream.submit(command)

    def _schedule(self, frame):
        return self.client.arrival() if frame is None else self.client.at_frame(frame)

    def set(self, name, value, frame=None):
        spec = _BY_NAME.get(name)
        if spec is None:
            raise ValueError(f"unknown control: {name}")
        raw = spec.encode(value)
        target_input, target_key = target_for(spec, self.instrument_mode)
        return self._submit(Parameter(GRAPH, target_input, target_key, raw,
                                      self._schedule(frame)))

    def waveform(self, oscillator, shape, frame=None):
        _integer(oscillator, 1, 3, "oscillator")
        return self.set(f"osc{oscillator}.waveform", shape, frame)

    def range(self, oscillator, feet, frame=None):
        _integer(oscillator, 1, 3, "oscillator")
        if type(feet) is not int or feet not in RANGE_FEET:
            raise ValueError(f"range: expected one of {RANGE_FEET} feet")
        return self.set(f"osc{oscillator}.range", RANGE_FEET.index(feet), frame)

    def fine(self, oscillator, cents, frame=None):
        _integer(oscillator, 1, 3, "oscillator")
        return self.set(f"osc{oscillator}.fine", cents, frame)

    def tune(self, oscillator, semitones, cents=0, frame=None):
        _integer(oscillator, 1, 3, "oscillator")
        _integer(semitones, -36, 24, "semitones")
        if type(cents) not in (int, float) or not -99 <= cents <= 99:
            raise ValueError("cents: expected -99..99")
        return self.set(f"osc{oscillator}.tune", semitones + cents / 100,
                        frame)

    def _midi(self, data, frame):
        if not self.midi_writable:
            raise ValueError("virtual MIDI unavailable for this keyboard source")
        return self._submit(Midi(KEYBOARD, data, self._schedule(frame)))

    def note_on(self, note, velocity=100, frame=None):
        return self._midi((0x90, _integer(note, 0, 127, "note"),
                           _integer(velocity, 1, 127, "velocity")), frame)

    def note_off(self, note, frame=None):
        return self._midi((0x80, _integer(note, 0, 127, "note"), 0), frame)

    def bend(self, value, frame=None):
        """Raw MIDI pitch bend: 0..16383, center 8192."""
        _integer(value, 0, 16383, "bend")
        return self._midi((0xE0, value & 127, value >> 7), frame)

    def modulation_wheel(self, value, frame=None):
        """Raw MIDI CC1: 0..127, independent of pitch bend."""
        return self._midi((0xB0, 1, _integer(value, 0, 127, "modulation wheel")),
                          frame)

    def sustain(self, enabled, frame=None):
        if type(enabled) is not bool:
            raise ValueError("sustain expects a boolean")
        return self._midi((0xB0, 64, 127 if enabled else 0), frame)

    def all_notes_off(self, frame=None):
        """CC123: releases held keys, respecting sustain."""
        return self._midi((0xB0, 123, 0), frame)

    def kill(self, frame=None):
        """CC120: shared keyboard kill, not scoped Panic or cancellation."""
        return self._midi((0xB0, 120, 0), frame)

    def mute(self, enabled):
        """Explicit host-wide output mute; not per-instrument note cleanup."""
        if type(enabled) is not bool or not self.mute_supported:
            raise ValueError("host mute unavailable or invalid")
        return self._submit(Mute(enabled))

    def close(self):
        """Release stream only; False means clean release is not established.

        No implicit notes, mute, retry, reopen, replay or daemon shutdown.
        """
        if self._closed:
            return self._close_clean
        self._closed = True
        if self._stream is None:
            self._close_clean = not self._registration_attempted
            return self._close_clean
        if self._stream.pending or self._stream.faulted:
            self._stream.abandon()
            return False
        self._stream.close()
        self._close_clean = True
        return True


_HELP = """Commands:
  controls | state | status
  set NAME VALUE | tune OSC SEMITONES [CENTS] | waveform OSC KEY
  range OSC FEET | fine OSC CENTS | set master.tune CENTS
  priority last|low|high | glide-mode legato|always | set keyboard.glide SECONDS
  retrigger legato|note_on|selection
  note-on NOTE [VELOCITY] | note-off NOTE | bend VALUE
  wheel VALUE (0..127) | sustain on|off | all-notes-off | kill | mute | unmute
  help | quit (shell only)
Bend is 0..16383 (8192 center); note/channel are MIDI 1.0.
Kill and mute affect shared resources; close does not release notes.
"""


def _execute(controller, fields):
    cmd, *args = fields
    if cmd == "controls" and not args:
        return [asdict(spec) for spec in controller.controls]
    if cmd == "state" and not args:
        return controller.state()
    if cmd == "status" and not args:
        return controller.playback_status()
    if cmd == "set" and len(args) == 2:
        spec = _BY_NAME.get(args[0])
        value = args[1] if spec and args[1] in spec.choices else float(args[1])
        return controller.set(args[0], value)
    if cmd == "waveform" and len(args) == 2:
        return controller.waveform(int(args[0]), args[1])
    if cmd == "priority" and len(args) == 1:
        return controller.set("keyboard.priority", args[0])
    if cmd == "retrigger" and len(args) == 1:
        return controller.set("keyboard.retrigger", args[0])
    if cmd == "glide-mode" and len(args) == 1:
        return controller.set("keyboard.glide_mode", args[0])
    if cmd == "range" and len(args) == 2:
        return controller.range(int(args[0]), int(args[1]))
    if cmd == "fine" and len(args) == 2:
        return controller.fine(int(args[0]), float(args[1]))
    if cmd == "tune" and len(args) in (2, 3):
        return controller.tune(int(args[0]), int(args[1]),
                               float(args[2]) if len(args) == 3 else 0)
    if cmd == "note-on" and len(args) in (1, 2):
        return controller.note_on(int(args[0]),
                                  int(args[1]) if len(args) == 2 else 100)
    if cmd == "note-off" and len(args) == 1:
        return controller.note_off(int(args[0]))
    if cmd == "bend" and len(args) == 1:
        return controller.bend(int(args[0]))
    if cmd == "wheel" and len(args) == 1:
        return controller.modulation_wheel(int(args[0]))
    if cmd == "sustain" and args in (["on"], ["off"]):
        return controller.sustain(args == ["on"])
    if cmd == "all-notes-off" and not args:
        return controller.all_notes_off()
    if cmd == "kill" and not args:
        return controller.kill()
    if cmd in ("mute", "unmute") and not args:
        return controller.mute(cmd == "mute")
    raise ValueError("unknown command or invalid arguments; use help")


def _print_result(result):
    if hasattr(result, "outcome"):
        data = asdict(result)
        data["outcome"]["type"] = type(result.outcome).__name__
        print(json.dumps(data, allow_nan=False), flush=True)
        return 1 if isinstance(result.outcome, (Rejected, Indeterminate)) else 0
    print(json.dumps(result, allow_nan=False), flush=True)
    return 0


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, epilog=_HELP,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", type=int)
    parser.add_argument("--instance")
    parser.add_argument("command", nargs=argparse.REMAINDER)
    args = parser.parse_args(argv)
    if args.command == ["help"]:
        print(_HELP)
        return 0
    token = os.environ.get("GRAFITED_TOKEN")
    if token is not None and (args.port is None or args.instance is not None):
        parser.error("explicit GRAFITED_TOKEN requires --port and no --instance")
    controller = None
    status = 0
    try:
        client = (Client(args.port, token) if token is not None else
                  Client.connect_local(port=args.port, instance=args.instance))
        controller = InstrumentController(client)
        if args.command and args.command != ["shell"]:
            status = _print_result(_execute(controller, args.command))
        else:
            print(_HELP, file=sys.stderr)
            while True:
                try:
                    line = input("subtractive> ")
                except EOFError:
                    break
                try:
                    fields = shlex.split(line)
                    if not fields:
                        continue
                    if fields == ["quit"]:
                        break
                    if fields == ["help"]:
                        print(_HELP)
                        continue
                    result = _execute(controller, fields)
                    _print_result(result)
                    if isinstance(getattr(result, "outcome", None), Indeterminate):
                        status = 1
                        break
                except ValueError as exc:
                    print(exc, file=sys.stderr)
    except (RuntimeError, ValueError, OSError) as exc:
        print(f"{type(exc).__name__}: {exc}", file=sys.stderr)
        status = 1
    except KeyboardInterrupt:
        status = 130
    finally:
        if controller is not None:
            try:
                if not controller.close():
                    print("stream release not established; state may be unresolved",
                          file=sys.stderr)
                    status = 1
            except (RuntimeError, OSError) as exc:
                print(f"stream close failed: {exc}", file=sys.stderr)
                status = 1
    return status


if __name__ == "__main__":
    sys.exit(main())
