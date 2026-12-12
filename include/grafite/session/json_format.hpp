// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#ifndef GRAFITE_SESSION_JSON_FORMAT_HPP
#define GRAFITE_SESSION_JSON_FORMAT_HPP

#include <cstddef>
#include <stdexcept>

namespace grafite::session {

/// Syntax, schema or serialization error; never raised in audio processing.
class SessionFormatError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

enum class JsonStyle { readable, compact };

namespace detail {
// Shared bound for the private codec and inline bounded file helpers.
inline constexpr std::size_t max_document_bytes = 8 * 1024 * 1024;
}  // namespace detail

}  // namespace grafite::session

#endif  // GRAFITE_SESSION_JSON_FORMAT_HPP
