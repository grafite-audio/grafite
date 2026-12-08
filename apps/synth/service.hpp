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

#ifndef GRAFITE_SYNTH_SERVICE_HPP
#define GRAFITE_SYNTH_SERVICE_HPP

#include "options.hpp"

namespace grafite::app::synth {

int launch(const Options& o);
void list_midi(const Options& o);
int self_test();
int self_test_multigraph();

}  // namespace grafite::app::synth

#endif  // GRAFITE_SYNTH_SERVICE_HPP
