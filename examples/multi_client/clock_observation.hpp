// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#pragma once

#include <cstdint>
#include <stdexcept>

namespace multi_client {

// Application-side policy for a successful status response without a
// coherent clock observation. The reader validates all other fields and
// propagates transport/protocol errors. Never retry a mutation here.
template<class Read, class Pause>
std::uint64_t observe_anchor(Read&& read, Pause&& pause)
{
    constexpr unsigned attempts = 4;
    for (unsigned i = 0; i < attempts; ++i) {
        const auto frame = read();
        if (frame) return *frame;
        if (i + 1 < attempts) pause();
    }
    throw std::runtime_error("processing clock anchor unavailable");
}

} // namespace multi_client
