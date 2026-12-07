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

#ifndef GRAFITE_EXAMPLE_MONOPHONIC_VOICE_HPP
#define GRAFITE_EXAMPLE_MONOPHONIC_VOICE_HPP

#include "synthesis_voice.hpp"
#include "../apps/common/synthesis/monophonic_voice.hpp"

// Compatibility forwarding for the existing standalone examples.
namespace grafite::examples {
using app::synthesis::MonophonicVoice;
using app::synthesis::connect_monophonic_voice;
}

#endif  // GRAFITE_EXAMPLE_MONOPHONIC_VOICE_HPP
