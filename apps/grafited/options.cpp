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

namespace grafite::daemon {

using app::synthesis::ratio;

unsigned number(const std::string& value, unsigned lo, unsigned hi)
{
    unsigned n = 0;
    const auto result = std::from_chars(value.data(), value.data() + value.size(), n);
    if (result.ec != std::errc{} || result.ptr != value.data() + value.size() ||
        n < lo || n > hi)
        throw std::invalid_argument("Invalid integer: " + value);
    return n;
}

bool supported(const std::string& name)
{
    if (name == "null") return true;
#ifdef GRAFITED_COREAUDIO
    if (name == "coreaudio") return true;
#endif
#ifdef GRAFITED_ALSA
    if (name == "alsa") return true;
#endif
    return false;
}

Options parse(int argc, char** argv)
{
    Options o;
    std::set<std::string> seen;
    for (int i = 1; i < argc; ++i) {
        const std::string arg(argv[i]);
        const auto eq = arg.find('=');
        const auto key = arg.substr(0, eq);
        const auto value = eq == std::string::npos ? std::string{} : arg.substr(eq + 1);
        if (!seen.insert(key).second)
            throw std::invalid_argument("Duplicate option: " + key);
        if (arg == "--demo") o.demo = true;
        else if (arg == "--state") o.state = true;
        else if (arg == "--cc-map") o.cc_map = true;
        else if (arg == "--list-midi") o.list_midi = true;
        else if (key == "--output-protection" && (value == "on" || value == "off"))
            o.protect_output = value == "on";
        else if (key == "--session" && !value.empty()) o.session_file = value;
        else if (key == "--save-session" && !value.empty()) o.save_session_file = value;
        else if (key == "--backend" && !value.empty()) o.backend = value;
        else if (key == "--pcm" && !value.empty()) o.pcm = value;
        else if (key == "--seconds") o.seconds = number(value, 1, 86400);
        else if (key == "--instruments") o.instruments = number(value, 1, 4);
        else if (key == "--voices") o.voices = number(value, 1, 128);
        else if (key == "--reserve") o.reserve = number(value, 0, 32);
        else if (key == "--channel") o.channel = number(value, 1, 16);
        else if (key == "--listen") o.listen = number(value, 0, 65535);
        else if (key == "--midi") o.midi = number(value, 0, 65535);
        else if (key == "--gain") o.gain = ratio(value.c_str());
        else throw std::invalid_argument("Unknown or incomplete option: " + arg);
    }
    if (!supported(o.backend))
        throw std::invalid_argument("No selected/compiled backend; choose --backend=null explicitly for silent testing");
    if (seen.count("--pcm") && o.backend != "alsa")
        throw std::invalid_argument("--pcm requires ALSA");
    if (o.backend == "alsa" && o.pcm == "null")
        throw std::invalid_argument("Use --backend=null for paced silent testing; ALSA null is unpaced");
    if (o.save_session_file && !o.session_file)
        throw std::invalid_argument("--save-session requires --session");
    if (o.session_file) {
        for (const auto* key : {"--demo", "--midi", "--list-midi", "--cc-map",
                               "--voices", "--reserve", "--channel", "--gain",
                               "--instruments"})
            if (seen.count(key))
                throw std::invalid_argument(std::string(key) +
                                            " is unavailable in session mode");
    }
    if (o.instruments > 1 && (!o.listen || o.demo))
        throw std::invalid_argument("Multiple instruments require --listen and no --demo");
    if (o.midi && o.demo)
        throw std::invalid_argument("--demo and --midi are exclusive producers");
    if (o.list_midi && (o.midi || o.demo || o.listen))
        throw std::invalid_argument("--list-midi cannot start a session");
    if (o.backend == "null" && (o.midi || o.list_midi))
        throw std::invalid_argument("Null backend has no physical MIDI selection");
#ifndef GRAFITED_COREMIDI
    if (o.backend == "coreaudio" && (o.midi || o.list_midi))
        throw std::invalid_argument("CoreMIDI not compiled");
#endif
#ifndef GRAFITED_LOCAL_HTTP
    if (o.listen) throw std::invalid_argument("Local HTTP not compiled");
#endif
    return o;
}

void usage()
{
    std::cout << "grafited [--backend=null"
#ifdef GRAFITED_COREAUDIO
              << "|coreaudio"
#endif
#ifdef GRAFITED_ALSA
              << "|alsa"
#endif
              << "] [--midi=INDEX | --demo] [--channel=1..16]\n"
                 "         [--voices=1..128] [--reserve=0..32] [--gain=0..1]\n"
                 "         [--instruments=1..4] [--seconds=N] [--state] [--cc-map] [--pcm=NAME]\n"
                 "         [--output-protection=on|off (default on)]\n"
                 "         [--listen=PORT (local HTTP; GRAFITED_TOKEN required)]\n"
                 "grafited --session=FILE [--save-session=FILE] [--backend=BACKEND]\n"
                 "         [--listen=PORT] [--seconds=N] [--state] [--pcm=NAME]\n"
                 "         [--output-protection=on|off]\n"
                 "grafited --list-midi [--backend=BACKEND]\n"
                 "grafited --self-test | --self-test-multigraph\n"
                 "Foreground service; Ctrl-C/SIGTERM stops it. HTTP is opt-in and loopback-only.\n";
}

}  // namespace grafite::daemon
