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

#ifndef GRAFITE_SYNTH_OPTIONS_HPP
#define GRAFITE_SYNTH_OPTIONS_HPP

#include "../common/service/host_config.hpp"

namespace grafite::app::synth {

struct Options : service::ServiceOptions {
    std::optional<unsigned> midi;
    std::optional<service::host_config::MidiSelector> configured_midi;
    bool has_midi() const noexcept { return midi.has_value() || configured_midi.has_value(); }
    unsigned voices = 8, channel = 1, reserve = 2, instruments = 1;
    double gain = 0.1;
    bool demo = false, cc_map = false, list_midi = false;
};

using service::number;
Options parse(int argc, char** argv);
void usage();

}  // namespace grafite::app::synth

#endif
