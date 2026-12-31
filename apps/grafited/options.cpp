// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
//
// A modular C++ framework for real-time and offline audio/DSP processing.
// GRAFITE is designed as a flexible foundation for building modular,
// reusable, and interoperable audio applications and processing components.
//
// Copyright (c) 2026 GRAFITE contributors.
//
// SPDX-License-Identifier: LGPL-3.0-or-later
//
// This file is part of GRAFITE and is distributed under the terms of the
// GNU Lesser General Public License. See the LICENSE file for details.
// =============================================================================

#include "options.hpp"
#include "signal_capture.hpp"

#include <iostream>
#include <limits>

namespace grafite::daemon {

Options parse(int argc, char** argv)
{
    Options o;
    namespace hc = app::service::host_config;
    auto config = hc::from_cli(argc, argv);
    hc::apply_common(o, config);
    if (const auto it = config.find("midi_bindings"); it != config.end()) {
        o.configured_midi = hc::bindings(it->second);
        config.erase(it);
    }
    if (const auto it = config.find("output_map"); it != config.end()) {
        o.output_map = host_output_map(it->second);
        config.erase(it);
    }
    if (const auto it = config.find("audio_input"); it != config.end()) {
        o.audio_input = hc::text(it->second);
        config.erase(it);
    }
    if (const auto it = config.find("input_pcm"); it != config.end()) {
        o.input_pcm = hc::text(it->second);
        config.erase(it);
    }
    hc::require_empty(config);
    bool cli_midi = false;
    std::set<std::string> seen;
    for (int i = 1; i < argc; ++i) {
        const std::string arg(argv[i]);
        const auto eq = arg.find('=');
        const auto key = arg.substr(0, eq);
        const auto value = eq == std::string::npos ? std::string{} : arg.substr(eq + 1);
        if (key == "--host") continue; // already parsed in the prepass
#ifdef GRAFITED_CORDA
        if (key == "--corda-bank") {
            if (value.empty()) throw std::invalid_argument("Expected --corda-bank=FILE");
            o.corda_banks.push_back(value);
            continue;
        }
#endif
        if (arg == "--no-midi") {
            if (cli_midi || !seen.insert(key).second)
                throw std::invalid_argument("Conflicting MIDI options");
            o.configured_midi.clear();
            continue;
        }
        if (key == "--midi-source" || key == "--merge-midi-source") {
            if (seen.count("--no-midi")) throw std::invalid_argument("Conflicting MIDI options");
            if (!cli_midi) { o.configured_midi.clear(); cli_midi = true; }
            const auto colon = value.find(':');
            if (colon == std::string::npos || colon == 0)
                throw std::invalid_argument("Expected " + key + "=QUEUE:INDEX");
            const auto index = number(value.substr(colon + 1), 0,
                                      std::numeric_limits<unsigned>::max());
            if (key == "--merge-midi-source")
                o.merged_midi_sources.emplace(value.substr(0, colon), index);
            else if (!o.midi_sources.emplace(value.substr(0, colon), index).second)
                throw std::invalid_argument("Duplicate MIDI queue binding");
            continue;
        }
        if (!seen.insert(key).second)
            throw std::invalid_argument("Duplicate option: " + key);
        if (app::service::parse_common(o, arg, key, value)) continue;
        if (key == "--session" && !value.empty()) o.session_file = value;
        else if (key == "--save-session" && !value.empty()) o.save_session_file = value;
        else if (key == "--output-map") o.output_map = parse_output_map(value);
        else if (key == "--audio-input" && !value.empty()) {
            if (seen.count("--no-audio-input"))
                throw std::invalid_argument("Conflicting audio input options");
            o.audio_input = value;
        } else if (arg == "--no-audio-input") {
            if (seen.count("--audio-input") || seen.count("--input-pcm"))
                throw std::invalid_argument("Conflicting audio input options");
            o.audio_input.reset();
            o.input_pcm.reset();
        } else if (key == "--input-pcm" && !value.empty()) {
            if (seen.count("--no-audio-input"))
                throw std::invalid_argument("Conflicting audio input options");
            o.input_pcm = value;
        } else if (key == "--capture-dir" && !value.empty()) o.capture_dir = value;
        else if (key == "--capture-frames")
            o.capture_frames = number(value, 1, SignalCapture::max_samples);
        else throw std::invalid_argument("Unknown or incomplete option: " + arg);
    }
    app::service::validate_common(o, seen);
    if (o.output_map && o.backend == "null")
        throw std::invalid_argument("Output map requires native playback");
    if (o.audio_input && o.backend != "coreaudio" && o.backend != "alsa")
        throw std::invalid_argument("Audio input requires native playback");
    if (o.input_pcm && (o.backend != "alsa" || !o.audio_input))
        throw std::invalid_argument("Input PCM requires enabled ALSA audio input");
    if (o.input_pcm && *o.input_pcm == "null")
        throw std::invalid_argument("ALSA null input is unpaced");
    if (!o.session_file) throw std::invalid_argument("--session is required");
    if (o.capture_dir.has_value() != o.capture_frames.has_value())
        throw std::invalid_argument("Capture requires both directory and frame capacity");
    if (o.capture_dir) {
        if (o.backend != "null")
            throw std::invalid_argument("Diagnostic capture requires the null backend");
        if (std::filesystem::exists(std::filesystem::symlink_status(*o.capture_dir)))
            throw std::invalid_argument("Capture directory already exists");
    }
    return o;
}

void usage()
{
    std::cout << "grafited --session=FILE [--save-session=FILE] [--backend=null"
#ifdef GRAFITED_COREAUDIO
              << "|coreaudio"
#endif
#ifdef GRAFITED_ALSA
              << "|alsa"
#endif
              << "] [--seconds=N] [--state] [--pcm=NAME]\n"
                 "         [--host=FILE] [--output-protection=on|off] [--listen=PORT|--no-listen]\n"
                 "         [--output-map=LEFT,RIGHT] (native only)\n"
                 "         [--audio-input=BUS|--no-audio-input] (native capture)\n"
                 "         [--input-pcm=NAME] (ALSA capture only)\n"
                 "         [--capture-dir=DIR --capture-frames=N] (null only)\n"
                 "         [--period-frames=N] [--buffer-frames=N] [--no-midi]\n"
                 "         [--midi-source=QUEUE:INDEX] (repeat for distinct queues)\n"
                 "         [--merge-midi-source=QUEUE:INDEX] (repeat for shared ingress)\n"
#ifdef GRAFITED_CORDA
                 "         [--corda-bank=FILE] (repeat for distinct local banks)\n"
#endif
                 "         grafited --list-midi\n"
                 "Foreground session host; Ctrl-C/SIGTERM stops it.\n"
                 "HTTP is opt-in, authenticated and loopback-only; automatic local discovery.\n"
                 "Set GRAFITED_TOKEN explicitly for manual mode.\n";
}

}  // namespace grafite::daemon
