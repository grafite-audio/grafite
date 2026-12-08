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

#ifndef GRAFITED_CONTROL_HPP
#define GRAFITED_CONTROL_HPP

#include <string_view>
#include "http_response.hpp"
#include "options.hpp"

namespace grafite::daemon {

class SynthRuntime;
class LocalHttp;

HttpResponse control_request(const Options& o, SynthRuntime& synth,
                             const LocalHttp& http,
                             std::string_view method, std::string_view target,
                             bool& shutdown);

}  // namespace grafite::daemon

#endif  // GRAFITED_CONTROL_HPP
