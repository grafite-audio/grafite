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

#include "../support/check.hpp"

#include <array>
#include <chrono>
#include <cmath>

#include "grafite/io/processing_profiler.hpp"

using namespace grafite;
using namespace grafite::io;
using namespace std::chrono_literals;

namespace {

class Constant final : public AudioProcessor {
public:
    unsigned calls = 0;
    void process(std::span<const ConstAudioBufferView>,
                 std::span<AudioBufferView> outputs,
                 FrameCount frames) noexcept override
    {
        ++calls;
        for (FrameCount i = 0; i < frames; ++i) outputs[0](0, i) = 0.5F;
    }
};

void test_statistics()
{
    ProcessingProfiler p(1000, 3);
    p.record(0, 999ms);
    p.record(1, 500us);
    p.record(2, 2ms);
    p.record(1, 1500us);
    p.record(1, 3ms);
    const auto t = p.summary();
    GRAFITE_CHECK(t.blocks == 4 && t.frames == 5 && t.retained == 3);
    GRAFITE_CHECK(t.over_budget == 2 && t.mean_us == 1750 && t.max_us == 3000);
    GRAFITE_CHECK(t.time_us.p95 == 2000 && t.time_us.p99 == 2000);
    GRAFITE_CHECK(t.time_us.p999 == 2000 && t.max_load_pct == 300);
    GRAFITE_CHECK(std::abs(t.mean_load_pct - 140) < 1e-10);
    GRAFITE_CHECK(t.load_pct.p99 == 150);
    p.reset();
    const auto empty = p.summary();
    GRAFITE_CHECK(empty.blocks == 0 && empty.retained == 0 && empty.max_us == 0);
    p.record(1, 1ms);
    GRAFITE_CHECK(p.summary().over_budget == 0);
    ProcessingProfiler no_samples(1000, 0);
    no_samples.record(1, 2ms);
    GRAFITE_CHECK(no_samples.summary().retained == 0);
    GRAFITE_CHECK(no_samples.summary().over_budget == 1);
    ProcessingProfiler ranks(1000, 1000);
    for (unsigned i = 1; i <= 1000; ++i) {
        ranks.record(1, std::chrono::microseconds(i));
    }
    const auto q = ranks.summary().time_us;
    GRAFITE_CHECK(q.p95 == 950 && q.p99 == 990 && q.p999 == 999);
}

void test_adapter()
{
    Constant inner;
    ProcessingProfiler p(48000, 4);
    ProfiledAudioProcessor wrapped(inner, p);
    AudioBuffer buffer(1, 8);
    std::array<AudioBufferView, 1> outputs{buffer.view()};
    wrapped.process({}, outputs, 0);
    wrapped.process({}, outputs, 3);
    GRAFITE_CHECK(inner.calls == 1 && buffer(0, 2) == 0.5F);
    GRAFITE_CHECK(buffer(0, 3) == 0);
    const auto t = p.summary();
    GRAFITE_CHECK(t.blocks == 1 && t.frames == 3 && t.retained == 1);
    GRAFITE_CHECK(t.mean_us >= 0);
}

}  // namespace

int main()
{
    test_statistics();
    test_adapter();
}
