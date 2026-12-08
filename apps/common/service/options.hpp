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

#ifndef GRAFITE_APP_SERVICE_OPTIONS_HPP
#define GRAFITE_APP_SERVICE_OPTIONS_HPP

#include <charconv>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>

namespace grafite::app::service {

struct ServiceOptions {
#ifdef GRAFITED_COREAUDIO
    std::string backend = "coreaudio";
#elif defined(GRAFITED_ALSA)
    std::string backend = "alsa";
#else
    std::string backend;
#endif
    std::string pcm = "default";
    std::optional<unsigned> listen;
    unsigned seconds = 0;
    bool state = false, protect_output = true;
};

inline unsigned number(const std::string& value, unsigned lo, unsigned hi)
{
    unsigned n = 0;
    const auto result = std::from_chars(value.data(), value.data() + value.size(), n);
    if (result.ec != std::errc{} || result.ptr != value.data() + value.size() ||
        n < lo || n > hi)
        throw std::invalid_argument("Invalid integer: " + value);
    return n;
}

inline bool supported(const std::string& name)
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

inline bool parse_common(ServiceOptions& o, const std::string& arg,
                         const std::string& key, const std::string& value)
{
    if (arg == "--state") o.state = true;
    else if (key == "--output-protection" && (value == "on" || value == "off"))
        o.protect_output = value == "on";
    else if (key == "--backend" && !value.empty()) o.backend = value;
    else if (key == "--pcm" && !value.empty()) o.pcm = value;
    else if (key == "--seconds") o.seconds = number(value, 1, 86400);
    else if (key == "--listen") o.listen = number(value, 0, 65535);
    else return false;
    return true;
}

inline void validate_common(const ServiceOptions& o, const std::set<std::string>& seen)
{
    if (!supported(o.backend))
        throw std::invalid_argument("No selected/compiled backend; choose --backend=null explicitly for silent testing");
    if (seen.count("--pcm") && o.backend != "alsa")
        throw std::invalid_argument("--pcm requires ALSA");
    if (o.backend == "alsa" && o.pcm == "null")
        throw std::invalid_argument("Use --backend=null for paced silent testing; ALSA null is unpaced");
#ifndef GRAFITED_LOCAL_HTTP
    if (o.listen) throw std::invalid_argument("Local HTTP not compiled");
#endif
}

}  // namespace grafite::app::service

#endif
