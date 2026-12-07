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

#include "grafite/io/detail/input_block_dispatch.hpp"

namespace {

using namespace grafite;
using namespace grafite::io;

class CountingSink final : public AudioInputSink {
public:
    CountingSink(ChannelCount channels, FrameCount stride, FrameCount cap)
        : channels_(channels), stride_(stride), cap_(cap)
    {
    }

    void process_input(ConstAudioBufferView input, FrameCount frames)
        noexcept override
    {
        GRAFITE_CHECK(input.channels() == channels_);
        GRAFITE_CHECK(input.frames() == frames);
        GRAFITE_CHECK(input.channel_stride() == stride_);
        GRAFITE_CHECK(frames > 0 && frames <= cap_);
        GRAFITE_CHECK(calls < sizes.size());
        for (ChannelCount ch = 0; ch < channels_; ++ch) {
            for (FrameCount i = 0; i < frames; ++i) {
                GRAFITE_CHECK(input(ch, i) == static_cast<Sample>(
                    ch * 10000 + total + i
                ));
            }
        }
        sizes[calls++] = frames;
        total += frames;
    }

    std::array<FrameCount, 8> sizes{};
    FrameCount calls = 0;
    FrameCount total = 0;

private:
    ChannelCount channels_;
    FrameCount stride_;
    FrameCount cap_;
};

void test_dispatch(ChannelCount channels, FrameCount frames,
                   FrameCount cap, FrameCount expected_calls,
                   FrameCount expected_last)
{
    constexpr FrameCount stride = 600;
    AudioBuffer storage(channels, stride);
    for (ChannelCount ch = 0; ch < channels; ++ch) {
        for (FrameCount i = 0; i < stride; ++i) {
            storage(ch, i) = static_cast<Sample>(ch * 10000 + i);
        }
    }
    CountingSink sink(channels, stride, cap);
    detail::deliver_input_blocks(
        sink, ConstAudioBufferView(storage.channel(0), channels, frames,
                                   stride), cap
    );
    GRAFITE_CHECK(sink.calls == expected_calls && sink.total == frames);
    if (expected_calls > 0) {
        GRAFITE_CHECK(sink.sizes[expected_calls - 1] == expected_last);
    }
}

}  // namespace

int main()
{
    test_dispatch(1, 512, 512, 1, 512);
    test_dispatch(1, 512, 256, 2, 256);
    test_dispatch(2, 513, 256, 3, 1);
    test_dispatch(2, 17, 256, 1, 17);
    test_dispatch(1, 0, 256, 0, 0);
    return 0;
}
