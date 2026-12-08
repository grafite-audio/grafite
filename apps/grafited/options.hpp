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

#ifndef GRAFITED_OPTIONS_HPP
#define GRAFITED_OPTIONS_HPP

#include <optional>
#include <string>

namespace grafite::daemon {

struct Options {
#ifdef GRAFITED_COREAUDIO
    std::string backend = "coreaudio";
#elif defined(GRAFITED_ALSA)
    std::string backend = "alsa";
#else
    std::string backend;
#endif
    std::string pcm = "default";
    std::optional<std::string> session_file, save_session_file;
    std::optional<unsigned> midi, listen;
    unsigned seconds = 0, voices = 8, channel = 1, reserve = 2;
    unsigned instruments = 1;
    double gain = 0.1;
    bool demo = false, state = false, cc_map = false, list_midi = false;
    bool protect_output = true;
};

unsigned number(const std::string& value, unsigned lo, unsigned hi);
Options parse(int argc, char** argv);
void usage();

}  // namespace grafite::daemon

#endif  // GRAFITED_OPTIONS_HPP
