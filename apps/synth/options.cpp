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
#include "../common/synthesis/application_support.hpp"

#include <charconv>
#include <iostream>
#include <set>
#include <stdexcept>

namespace grafite::app::synth {

using app::synthesis::ratio;

Options parse(int argc, char** argv)
{
    Options o;
    auto config = service::host_config::from_cli(argc, argv);
    service::host_config::apply_common(o, config);
    if (const auto it = config.find("midi"); it != config.end()) {
        o.configured_midi = service::host_config::selector(it->second);
        config.erase(it);
    }
    service::host_config::require_empty(config);
    std::set<std::string> seen;
    for (int i = 1; i < argc; ++i) {
        const std::string arg(argv[i]);
        const auto eq = arg.find('=');
        const auto key = arg.substr(0, eq);
        const auto value = eq == std::string::npos ? std::string{} : arg.substr(eq + 1);
        if (key == "--host") continue;
        if (!seen.insert(key).second)
            throw std::invalid_argument("Duplicate option: " + key);
        if (service::parse_common(o, arg, key, value)) continue;
        if (arg == "--demo") o.demo = true;
        else if (arg == "--cc-map") o.cc_map = true;
        else if (arg == "--list-midi") o.list_midi = true;
        else if (key == "--instruments") o.instruments = number(value, 1, 4);
        else if (key == "--voices") o.voices = number(value, 1, 128);
        else if (key == "--reserve") o.reserve = number(value, 0, 32);
        else if (key == "--channel") o.channel = number(value, 1, 16);
        else if (key == "--midi") {
            o.midi = number(value, 0, 65535);
            o.configured_midi.reset();
        }
        else if (arg == "--no-midi") { o.midi.reset(); o.configured_midi.reset(); }
        else if (key == "--gain") o.gain = ratio(value.c_str());
        else throw std::invalid_argument("Unknown or incomplete option: " + arg);
    }
    service::validate_common(o, seen);
    if (seen.count("--midi") && seen.count("--no-midi"))
        throw std::invalid_argument("Conflicting MIDI options");
    if (o.instruments > 1 && (!o.listen || o.demo))
        throw std::invalid_argument("Multiple instruments require --listen and no --demo");
    if (o.has_midi() && o.demo)
        throw std::invalid_argument("--demo and --midi are exclusive producers");
    if (o.list_midi && (o.has_midi() || o.demo || o.listen))
        throw std::invalid_argument("--list-midi cannot start a session");
    if (o.backend == "null" && (o.has_midi() || o.list_midi))
        throw std::invalid_argument("Null backend has no physical MIDI selection");
#ifndef GRAFITED_COREMIDI
    if (o.backend == "coreaudio" && (o.has_midi() || o.list_midi))
        throw std::invalid_argument("CoreMIDI not compiled");
#endif
    return o;
}

void usage()
{
    std::cout << "grafite_synth [--backend=null"
#ifdef GRAFITED_COREAUDIO
              << "|coreaudio"
#endif
#ifdef GRAFITED_ALSA
              << "|alsa"
#endif
              << "] [--midi=INDEX | --demo] [--channel=1..16]\n"
                 "         [--voices=1..128] [--reserve=0..32] [--gain=0..1]\n"
                 "         [--instruments=1..4] [--seconds=N] [--state] [--cc-map] [--pcm=NAME]\n"
                 "         [--host=FILE] [--no-midi] [--no-listen]\n"
                 "         [--period-frames=N] [--buffer-frames=N]\n"
                 "         [--output-protection=on|off (default on)]\n"
                 "         [--listen=PORT (local HTTP; automatic discovery)]\n"
                 "grafite_synth --list-midi [--backend=BACKEND]\n"
                 "grafite_synth --self-test | --self-test-multigraph\n"
                 "Foreground service; Ctrl-C/SIGTERM stops it. HTTP is opt-in and loopback-only.\n";
}

}  // namespace grafite::app::synth
