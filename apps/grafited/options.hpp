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

#include <map>
#include <string>
#include <vector>

#include "native_output_mapping.hpp"

namespace grafite::daemon {

struct Options : app::service::ServiceOptions {
    std::optional<std::string> session_file, save_session_file, capture_dir;
    std::optional<unsigned> capture_frames;
    std::vector<std::string> corda_banks;
    std::optional<OutputMap> output_map;
    std::optional<std::string> audio_input, input_pcm;
    std::map<std::string, unsigned> midi_sources;
    std::multimap<std::string, unsigned> merged_midi_sources;
    std::vector<app::service::host_config::MidiBinding> configured_midi;
};

using app::service::number;
Options parse(int argc, char** argv);
void usage();

}  // namespace grafite::daemon

#endif
