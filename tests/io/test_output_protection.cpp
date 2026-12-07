// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "grafite/io/output_protection_processor.hpp"

#include <array>
#include <limits>

using namespace grafite;
using namespace grafite::io;

class Source final : public AudioProcessor {
public:
    void begin_render_batch(std::optional<HostTime> time) noexcept override
    { ++begins; anchor = time; }
    void end_render_batch() noexcept override { ++ends; }

    void process(std::span<const ConstAudioBufferView>,
                 std::span<AudioBufferView> outputs,
                 FrameCount frames) noexcept override
    {
        ++calls;
        const std::array<Sample, 8> values{
            -2, -1, -0.5F, 0, 1, 2,
            std::numeric_limits<Sample>::quiet_NaN(),
            std::numeric_limits<Sample>::infinity()};
        for (auto out : outputs)
            for (ChannelCount ch = 0; ch < out.channels(); ++ch)
                for (FrameCount i = 0; i < frames; ++i)
                    out(ch, i) = values[i];
    }

    unsigned calls = 0, begins = 0, ends = 0;
    std::optional<HostTime> anchor;
};

int main()
{
    Source source;
    OutputProtectionProcessor protection(source);
    AudioBuffer a(2, 10), b(1, 10);
    a(0, 8) = b(0, 8) = 123;
    std::array<AudioBufferView, 2> outputs{a.view(), b.view()};
    protection.begin_render_batch(123);
    protection.process({}, outputs, 8);
    protection.end_render_batch();
    GRAFITE_CHECK(source.calls == 1 && source.begins == 1 && source.ends == 1);
    GRAFITE_CHECK(source.anchor == 123);
    const std::array<Sample, 8> expected{-1, -1, -0.5F, 0, 1, 1, 0, 0};
    for (auto out : outputs)
        for (ChannelCount ch = 0; ch < out.channels(); ++ch)
            for (FrameCount i = 0; i < expected.size(); ++i)
                GRAFITE_CHECK(out(ch, i) == expected[i]);
    GRAFITE_CHECK(a(0, 8) == 123 && b(0, 8) == 123);
    GRAFITE_CHECK(protection.stats().clipped == 6);
    GRAFITE_CHECK(protection.stats().nonfinite == 6);
    protection.process({}, outputs, 0);
    GRAFITE_CHECK(source.calls == 1);
    std::array<AudioBufferView, 2> invalid{a.view(), {nullptr, 1, 10, 10}};
    protection.process({}, invalid, 4);
    GRAFITE_CHECK(source.calls == 1 && protection.stats().invalid_blocks == 1);
    GRAFITE_CHECK(a(0, 0) == 0 && a(0, 4) == 1);
    OutputProtectionProcessor transparent(source, false);
    transparent.process({}, outputs, 8);
    GRAFITE_CHECK(a(0, 0) == -2 && a(0, 5) == 2);
    GRAFITE_CHECK(std::isnan(a(0, 6)) && std::isinf(a(0, 7)));
    GRAFITE_CHECK(transparent.stats().clipped == 0);
    GRAFITE_CHECK(transparent.stats().nonfinite == 0);
}
