#!/usr/bin/env python3
"""Regenerate the optional polyphonic session from the shipped mono recipe.

This is an offline source-maintenance command, not part of daemon startup
or the processing path. The mono definition remains the source of truth.
"""

import argparse
import json
from pathlib import Path


HERE = Path(__file__).resolve().parent
MONO = HERE / "subtractive.session.json"
POLY = HERE / "subtractive_poly.session.json"
VOICE_INPUTS = ("frequency", "gate", "velocity", "wheel", "bend", "sustain")
OUTSIDE = {
    "notes", "master", "external_clamp", "external_level",
    "enable_external", "sum3external", "feedback_send_clamp",
    "feedback_level", "feedback_return_clamp", "enable_feedback",
    "sum3feedback",
}


def owner(endpoint):
    return endpoint.split(":", 1)[0]


def build(document):
    """Derive a fixed eight-voice, mono-output recipe; no runtime rewrite."""
    if document["id"] != "subtractive" or len(document["graphs"]) != 1:
        raise ValueError("Expected the monophonic subtractive session")
    if document.get("parameter_state"):
        raise ValueError("Review initial parameter state before generating voices")
    mono = document["graphs"][0]
    modules = {module["id"]: module for module in mono["modules"]}
    if not OUTSIDE <= modules.keys():
        raise ValueError("Monophonic routing changed; review polyphonic recipe")
    inside = modules.keys() - OUTSIDE
    links = []
    inputs = []
    mixer_connected = False
    for link in mono["audio_connections"]:
        source, destination = link["source"], link["destination"]
        if owner(destination) not in inside:
            continue
        if owner(source) in inside:
            links.append(link)
        elif owner(source) == "notes":
            port = source.split(":", 1)[1]
            if port in VOICE_INPUTS:
                inputs.append({"source": port, "destination": destination})
            elif port not in ("retrigger", "kill"):
                raise ValueError(f"Unsupported note controller port: {port}")
        elif source == "sum3feedback:signal" and destination == "mix:b":
            links.append({"source": "sum3noise:signal", "destination": "mix:b"})
            mixer_connected = True
        else:
            raise ValueError(f"Unreviewed connection into voice: {link}")
    if not mixer_connected:
        raise ValueError("Expected external/feedback mixer boundary")

    buses = [p for p in mono["parameter_buses"] if owner(p["destination"]) in inside]
    scalars = [p for p in mono["parameters"] if owner(p["destination"]) in inside]
    names = {p["input"] for p in buses + scalars}
    voice = {
        "id": "subtractive_voice",
        "label": "Subtractive voice",
        "modules": [m for m in mono["modules"] if m["id"] in inside],
        "audio_inputs": [{"id": name, "channels": 1} for name in VOICE_INPUTS],
        "audio_outputs": [{"id": "audio", "channels": 1},
                          {"id": "complete", "channels": 1}],
        "event_inputs": [p for p in mono["event_inputs"] if p["id"] in names],
        "audio_input_connections": inputs,
        "audio_connections": links,
        "audio_output_connections": [
            {"source": "amp:audio", "destination": "audio"},
            {"source": "amp_env:complete", "destination": "complete"},
        ],
        "event_input_connections": [p for p in mono["event_input_connections"]
                                    if p["source"] in names],
        "parameter_buses": buses,
        "parameters": scalars,
    }
    notes, master = modules["notes"]["config"], modules["master"]["config"]
    return {
        "format": document["format"],
        "schema_version": document["schema_version"],
        "id": "subtractive_poly",
        "label": "Eight-voice subtractive instrument",
        "processing": document["processing"],
        "composites": [{
            "type": "local.subtractive_poly",
            "contract_version": "1.0",
            "polyphony": {
                "voice_interface": {"type": "grafite.voice.midi1", "version": "1.0"},
                "voices": 8, "reserve": 2, "channels": 1,
                "channel": notes["channel"], "bend_range": notes["bend_range"],
                # The pool applies a shared smoothed master during summation.
                "master_gain": master["initial_gain"],
                "smoothing_seconds": master["smoothing_seconds"],
                "mix": "root_capacity", "steal_seconds": 0.002,
                "overlap_seconds": 0.01, "parameter_keys": "qualified",
            },
            "graph": voice,
        }],
        "graphs": [{
            "id": mono["id"],
            "label": "Polyphonic instrument",
            "modules": [{"id": "synth", "type": "local.subtractive_poly",
                         "contract_version": "1.0", "config": {}}],
            "audio_outputs": [next(p for p in mono["audio_outputs"] if p["id"] == "mono")],
            "event_inputs": [{"id": "midi"}, {"id": "parameters"}],
            "audio_output_connections": [{"source": "synth:audio", "destination": "mono"}],
            "event_input_connections": [{"source": "midi", "destination": "synth:midi"},
                                        {"source": "parameters", "destination": "synth:parameters"}],
            "parameter_buses": [{"input": "parameters", "destination": "synth:parameters"}],
        }],
        "audio_outputs": document["audio_outputs"],
        "event_inputs": [
            next(q for q in document["event_inputs"] if q["id"] == "keyboard"),
            {"id": "parameter_control", "input": "voice:parameters", "capacity": 256},
        ],
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="verify the shipped recipe")
    args = parser.parse_args()
    generated = json.dumps(build(json.loads(MONO.read_text(encoding="utf-8"))), indent=2) + "\n"
    if args.check:
        if POLY.read_text(encoding="utf-8") != generated:
            parser.exit(1, "Polyphonic recipe differs; regenerate and review.\n")
        print("Polyphonic recipe matches monophonic source")
    else:
        POLY.write_text(generated, encoding="utf-8")


if __name__ == "__main__":
    main()
