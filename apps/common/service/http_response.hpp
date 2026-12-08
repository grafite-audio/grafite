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

#ifndef GRAFITED_HTTP_RESPONSE_HPP
#define GRAFITED_HTTP_RESPONSE_HPP

#include <string>

namespace grafite::app::service {

struct HttpResponse {
    unsigned code;
    std::string body;
    std::string content_type = "application/json";
};

inline HttpResponse http_error(unsigned code, const char* message)
{
    // All callers supply fixed ASCII error identifiers, not user input.
    return {code, std::string("{\"error\":\"") + message + "\"}"};
}

}  // namespace grafite::app::service

#endif  // GRAFITED_HTTP_RESPONSE_HPP
