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

#ifndef GRAFITE_SYNTH_CONTROL_HPP
#define GRAFITE_SYNTH_CONTROL_HPP

#include <string_view>
#include "../common/service/http_response.hpp"
#include "options.hpp"

namespace grafite::app::service { class LocalHttp; }

namespace grafite::app::synth {

using service::HttpResponse;
using service::LocalHttp;
class SynthRuntime;

HttpResponse control_request(const Options& o, SynthRuntime& synth,
                             const LocalHttp& http,
                             std::string_view method, std::string_view target,
                             bool& shutdown);

}  // namespace grafite::app::synth

#endif  // GRAFITE_SYNTH_CONTROL_HPP
