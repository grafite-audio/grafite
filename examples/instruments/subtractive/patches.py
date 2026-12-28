"""Application patch vocabulary, distinct from prepared graph presets.

All values use the independent controller's musical units. This document
contains neither daemon identity nor receiver metadata or transient MIDI.
"""
import json
import math

from controller import CONTROLS, controls_for

FORMAT = "grafite.subtractive.patch"
MAX_PATCH_BYTES = 8192
SPECS = {s.name: s for s in CONTROLS}


def label_ok(label):
    return (isinstance(label, str) and 1 <= len(label) <= 80
            and all(c.isprintable() for c in label))


def validate(patch):
    if not isinstance(patch, dict):
        raise ValueError("Expected subtractive application patch")
    version = patch.get("schema_version")
    fields = {"format", "schema_version", "label", "controls"}
    mode = "mono"
    if version == 2:
        fields.add("mode")
        mode = "poly"
        if patch.get("mode") != mode:
            raise ValueError("Schema 2 requires poly mode")
    if (set(patch) != fields or patch["format"] != FORMAT
            or type(version) is not int or version not in (1, 2)
            or not label_ok(patch["label"])
            or not isinstance(patch["controls"], dict)
            or set(patch["controls"]) != {s.name for s in controls_for(mode)}):
        raise ValueError("Expected a complete mode-specific subtractive application patch")
    for name, value in patch["controls"].items():
        spec = SPECS[name]
        # Stable symbolic codes, not ambiguous numeric choice indices.
        if spec.choices and not isinstance(value, str):
            raise ValueError(f"{name}: expected symbolic choice")
        spec.encode(value)
    return patch


def parse(text):
    if not isinstance(text, str) or len(text.encode("utf-8")) > MAX_PATCH_BYTES:
        raise ValueError("Patch exceeds the application size limit")

    def unique(pairs):
        result = {}
        for key, value in pairs:
            if key in result:
                raise ValueError("Duplicate patch field: " + key)
            result[key] = value
        return result

    def nonfinite(_):
        raise ValueError("Nonfinite patch value")

    return validate(json.loads(text, object_pairs_hook=unique,
                               parse_constant=nonfinite))


def make(label, controls, mode="mono"):
    patch = dict(format=FORMAT, schema_version=1, label=label,
                 controls=dict(controls))
    if mode == "poly":
        patch.update(schema_version=2, mode="poly")
    elif mode != "mono":
        raise ValueError("Unknown patch mode")
    return validate(patch)


def capture(label, pages, generation, mode="mono"):
    expected = len(controls_for(mode))
    # The shipped instrument fits in one SDK parameter page. Do not
    # combine separate applied publications or synthesize missing values.
    if len(pages) != 1:
        raise ValueError("Capture requires one complete applied parameter page")
    page = pages[0]
    if (page["generation"] != generation or page["offset"] != 0
            or page["total"] != expected or page["applied_frame_end"] is None
            or len(page["values"]) != expected):
        raise ValueError("Complete applied observation unavailable")
    values = {}
    for value in page["values"]:
        # Refuse to capture while a requested change has not reached
        # applied state. Tiny representation differences are tolerated.
        raw = value["applied_raw"]
        if (raw is None or value["requested_raw"] is None
                or not math.isfinite(raw) or not math.isfinite(value["requested_raw"])
                or not math.isclose(raw, value["requested_raw"],
                                           rel_tol=1e-7, abs_tol=1e-9)):
            raise ValueError("Requested and applied patch targets differ")
        values[value["name"]] = value["applied"]
    return make(label, values, mode)


# Musical defaults of the shipped session. Independently checked against
# the actual daemon, not used to initialize the processing graph.
BASE = {
    "osc1.tune": 0, "osc1.level": 75, "osc1.enabled": "on",
    "osc1.waveform": "saw", "osc1.range": "unison", "osc1.fine": 0,
    "osc2.tune": 0.07, "osc2.level": 55, "osc2.enabled": "on",
    "osc2.waveform": "saw", "osc2.range": "unison", "osc2.fine": 0,
    "osc3.tune": -12, "osc3.level": 25, "osc3.enabled": "on",
    "osc3.waveform": "square", "osc3.range": "unison", "osc3.fine": 0,
    "osc3.frequency_mode": "follow", "osc3.frequency": 440,
    "osc3.frequency_range": "normal", "modulation.mix": 0,
    "osc1.modulation_depth": 2, "osc1.modulation_enabled": "off",
    "osc2.modulation_depth": 2, "osc2.modulation_enabled": "off",
    "noise.level": 50, "noise.enabled": "off", "noise.color": "white",
    "external.level": 0, "external.enabled": "off",
    "feedback.level": 0, "feedback.enabled": "off",
    "master.tune": 0, "keyboard.glide": 0, "keyboard.priority": "last",
    "keyboard.glide_mode": "legato", "keyboard.retrigger": "legato",
    "filter.cutoff": 600, "filter.resonance": 100 / 6, "filter.drive": 1,
    "filter.contour": 2500, "filter.modulation_depth": 1,
    "filter.modulation_enabled": "off", "filter.keyboard_tracking": 0,
    "contour.release_mode": "independent",
    "filter_env.attack": 0.015, "filter_env.decay": 0.25,
    "filter_env.sustain": 25, "filter_env.release": 0.18,
    "amp_env.attack": 0.01, "amp_env.decay": 0.12,
    "amp_env.sustain": 75, "amp_env.release": 0.18, "master.gain": 0.08,
}

ISOLATED = {**BASE, "osc1.enabled": "off", "osc2.enabled": "off",
            "osc3.enabled": "off", "filter.cutoff": 6000,
            "filter.contour": 0, "filter.resonance": 16.666666666666668,
            "amp_env.sustain": 100, "master.gain": 0.16}


def oscillator(i):
    return {**ISOLATED, f"osc{i}.enabled": "on", f"osc{i}.level": 75,
            f"osc{i}.tune": 0, f"osc{i}.waveform": "sine"}


FACTORIES = {
    "default": ("Shipped default", "Original three-oscillator patch.", BASE),
    **{f"osc{i}": (f"Oscillator {i} only", "Compare waveform, range and fine tune.",
                   oscillator(i)) for i in range(1, 4)},
    "noise": ("Noise only", "Compare white/pink noise and level.",
              {**ISOLATED, "noise.enabled": "on", "noise.level": 75}),
    "fixed": ("OSC3 fixed pitch", "Play different keys; change fixed frequency.",
              {**oscillator(3), "osc3.frequency_mode": "fixed"}),
    "vibrato": ("Pitch modulation", "Move CC1; OSC3 is a silent 5 Hz source.",
                {**oscillator(1), "osc3.frequency_mode": "fixed",
                 "osc3.frequency_range": "low", "osc3.frequency": 320,
                 "osc3.tune": 0, "osc3.waveform": "sine",
                 "osc1.modulation_enabled": "on"}),
    "filter": ("Ladder sweep", "Sweep cutoff, resonance and drive.",
               {**oscillator(1), "osc1.waveform": "saw",
                "filter.cutoff": 1200}),
    "filter-mod": ("Filter modulation", "CC1 moves cutoff; pitch modulation is off.",
                   {**oscillator(1), "osc1.waveform": "saw",
                    "osc3.frequency_mode": "fixed", "osc3.frequency_range": "low",
                    "osc3.frequency": 320, "osc3.tune": 0, "osc3.waveform": "sine",
                    "filter.cutoff": 1200, "filter.modulation_enabled": "on",
                    "filter.modulation_depth": 2}),
    "contours": ("Contours and release", "Compare release modes and articulation.",
                 {**oscillator(1), "amp_env.attack": 0.05,
                  "amp_env.decay": 0.12, "amp_env.sustain": 60,
                  "amp_env.release": 0.6, "filter.cutoff": 500,
                  "filter.contour": 3000}),
    "feedback": ("Feedback comparison", "Return disabled; enable deliberately at low volume.",
                 {**oscillator(1), "osc1.waveform": "saw", "filter.cutoff": 3000,
                  "filter.drive": 4, "feedback.level": 0.5,
                  "master.gain": 0.08}),
    "external": ("External input", "Input disabled; enable only with intended line source.",
                 {**ISOLATED, "external.level": 25, "master.gain": 0.08}),
}


def factory(key):
    if not isinstance(key, str) or key not in FACTORIES:
        raise ValueError("Unknown factory patch")
    label, _, controls = FACTORIES[key]
    return make(label, controls)


MONO_FACTORIES = frozenset({"external", "feedback"})


def catalog():
    return [dict(id=key, label=label, description=description,
                 mono_only=key in MONO_FACTORIES)
            for key, (label, description, _) in FACTORIES.items()]
