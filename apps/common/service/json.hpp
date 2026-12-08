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

#ifndef GRAFITED_JSON_HPP
#define GRAFITED_JSON_HPP

#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace grafite::app::service {

inline std::ostringstream json_stream()
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(17) << std::boolalpha;
    return out;
}

inline void json_string(std::ostream& out, std::string_view value)
{
    out << '"';
    constexpr char hex[] = "0123456789abcdef";
    for (unsigned char c : value) {
        if (c == '"' || c == '\\') out << '\\' << static_cast<char>(c);
        else if (c < 32) out << "\\u00" << hex[c >> 4] << hex[c & 15];
        else out << static_cast<char>(c);
    }
    out << '"';
}

inline double real_number(std::string_view value)
{
    std::istringstream in{std::string(value)};
    in.imbue(std::locale::classic());
    double x = 0;
    in >> std::noskipws >> x;
    if (!in || !in.eof() || !std::isfinite(x))
        throw std::invalid_argument("Invalid number");
    return x;
}

}  // namespace grafite::app::service

#endif  // GRAFITED_JSON_HPP
