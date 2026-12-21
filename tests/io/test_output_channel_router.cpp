// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "../support/check.hpp"
#include "../../apps/grafited/native_output_mapping.hpp"
#include "../../apps/common/service/output_mute.hpp"
#include "grafite/io/output_channel_router.hpp"
#include "grafite/io/silent_input_processor.hpp"
#include "grafite/io/output_protection_processor.hpp"

#include <array>
#include "grafite/io/planar_output_renderer.hpp"

using namespace grafite;
using namespace grafite::daemon;

namespace {

template<class F> void reject(F action)
{
    bool rejected = false;
    try { action(); }
    catch (const std::invalid_argument&) { rejected = true; }
    catch (const session::SessionFormatError&) { rejected = true; }
    GRAFITE_CHECK(rejected);
}

class Source final : public io::AudioProcessor {
public:
    void begin_render_batch(std::optional<io::HostTime> t) noexcept override
    { ++begins; anchor = t; }
    void end_render_batch() noexcept override { ++ends; }

    void process(std::span<const ConstAudioBufferView> inputs,
                 std::span<AudioBufferView> outputs,
                 FrameCount frames) noexcept override
    {
        GRAFITE_CHECK(outputs.size() == 1);
        GRAFITE_CHECK(inputs.size() == expected_inputs);
        ++calls;
        if (check_silence)
            for (const auto& bus : inputs)
                for (ChannelCount ch = 0; ch < bus.channels(); ++ch)
                    for (FrameCount i = 0; i < frames; ++i)
                        GRAFITE_CHECK(bus(ch, i) == 0);
        if (!write) return;
        for (ChannelCount ch = 0; ch < outputs[0].channels(); ++ch)
            for (FrameCount i = 0; i < frames; ++i)
                outputs[0](ch, i) = constant ? 2.0F :
                    static_cast<Sample>(100 * ch + position + i);
        position += frames;
    }

    FrameCount position = 0;
    unsigned calls = 0, begins = 0, ends = 0, expected_inputs = 0;
    bool write = true, constant = false, check_silence = false;
    std::optional<io::HostTime> anchor;
};

void mapping_policy()
{
    const auto parse = [](const char* json) {
        return session::detail::Parser(json).parse();
    };
    GRAFITE_CHECK(parse_output_map("0,0") == OutputMap{0, 0});
    GRAFITE_CHECK(parse_output_map("1,0") == OutputMap{1, 0});
    GRAFITE_CHECK(host_output_map(parse("[0,0]")) == OutputMap{0, 0});
    for (const auto* invalid : {"", "0", "0,", "0,0,0", "-1,0", "32,0", "0, 0"})
        reject([&] { (void)parse_output_map(invalid); });
    for (const auto* invalid : {"[]", "[0]", "[0,0,0]", "[true,0]", "[-1,0]"})
        reject([&] { (void)host_output_map(parse(invalid)); });

    GRAFITE_CHECK(!native_output_mapping({2}, std::nullopt));
    GRAFITE_CHECK(native_output_mapping({1}, OutputMap{0, 0}));
    GRAFITE_CHECK(native_output_mapping({3}, OutputMap{2, 1}));
    reject([] { (void)native_output_mapping({1}, std::nullopt); });
    reject([] { (void)native_output_mapping({1}, OutputMap{0, 1}); });
    reject([] { (void)native_output_mapping({1, 1}, OutputMap{0, 0}); });
    reject([] { (void)native_output_mapping({}, OutputMap{0, 0}); });
}

void routing()
{
    Source source;
    io::OutputChannelRouter router(source, 1, 4, io::ChannelRouting({0, 0}));
    AudioBuffer stereo(2, 6);
    std::array<AudioBufferView, 1> out{stereo.view()};
    stereo(0, 5) = stereo(1, 5) = 123;
    router.begin_render_batch(123);
    router.process({}, out, 4);
    router.process({}, out, 1);
    router.end_render_batch();
    GRAFITE_CHECK(source.begins == 1 && source.ends == 1 && source.anchor == 123);
    GRAFITE_CHECK(source.calls == 2 && source.position == 5);
    GRAFITE_CHECK(stereo(0, 0) == 4 && stereo(1, 0) == 4);
    GRAFITE_CHECK(stereo(0, 3) == 3 && stereo(1, 3) == 3);
    GRAFITE_CHECK(stereo(0, 5) == 123 && stereo(1, 5) == 123);
    router.process({}, out, 0);
    GRAFITE_CHECK(source.calls == 2 && router.invalid_blocks() == 0);
    router.process({}, out, 5);
    GRAFITE_CHECK(source.calls == 2 && router.invalid_blocks() == 1);
    GRAFITE_CHECK(stereo(0, 0) == 0 && stereo(1, 4) == 0);
    GRAFITE_CHECK(stereo(0, 5) == 123);
    AudioBuffer wrong(1, 4);
    wrong(0, 0) = 1;
    std::array<AudioBufferView, 1> bad{wrong.view()};
    router.process({}, bad, 4);
    router.process({}, {}, 4);
    GRAFITE_CHECK(wrong(0, 0) == 0 && router.invalid_blocks() == 3);
    GRAFITE_CHECK(source.calls == 2 && source.position == 5);
    std::array<AudioBufferView, 1> malformed{{{nullptr, 2, 4, 4}}};
    router.process({}, malformed, 4);
    GRAFITE_CHECK(router.invalid_blocks() == 4 && source.calls == 2);

    router.process({}, out, 4);
    GRAFITE_CHECK(stereo(0, 0) == 5);
    source.write = false;
    router.process({}, out, 4);
    GRAFITE_CHECK(stereo(0, 0) == 0 && stereo(1, 3) == 0);

    Source multi;
    multi.expected_inputs = 1;
    AudioBuffer input(1, 4);
    const std::array<ConstAudioBufferView, 1> in{input.view()};
    io::OutputChannelRouter swap(multi, 3, 4, io::ChannelRouting({2, 1}));
    swap.process(in, out, 4);
    GRAFITE_CHECK(stereo(0, 3) == 203 && stereo(1, 3) == 103);
    io::OutputChannelRouter identity(multi, 2, 4, io::ChannelRouting({0, 1}));
    identity.process(in, out, 4);
    GRAFITE_CHECK(stereo(0, 0) == 4 && stereo(1, 0) == 104);
    reject([&] {
        io::OutputChannelRouter invalid(source, 1, 4, io::ChannelRouting({1}));
    });
}

void render_batch()
{
    Source source;
    io::OutputChannelRouter router(source, 1, 4, io::ChannelRouting({0, 0}));
    AudioBuffer scratch(2, 4);
    io::PlanarOutputRenderer renderer(router, scratch);
    std::array<Sample, 11> left{}, right{};
    left.back() = right.back() = 123;
    GRAFITE_CHECK(renderer.render(left.data(), right.data(), 10, 123));
    GRAFITE_CHECK(source.calls == 3 && source.position == 10);
    GRAFITE_CHECK(source.begins == 1 && source.ends == 1 && source.anchor == 123);
    for (FrameCount i = 0; i < 10; ++i)
        GRAFITE_CHECK(left[i] == static_cast<Sample>(i) && left[i] == right[i]);
    GRAFITE_CHECK(left.back() == 123 && right.back() == 123);
    GRAFITE_CHECK(router.invalid_blocks() == 0);
}

void silent_input()
{
    Source source;
    source.expected_inputs = 2;
    source.check_silence = true;
    io::OutputChannelRouter router(source, 1, 4, io::ChannelRouting({0, 0}));
    const std::array<ChannelCount, 2> widths{1, 3};
    io::SilentInputProcessor adapter(router, widths, 4);
    AudioBuffer stereo(2, 6);
    std::array<AudioBufferView, 1> out{stereo.view()};
    stereo(0, 5) = stereo(1, 5) = 123;
    adapter.begin_render_batch(123);
    adapter.process({}, out, 4);
    adapter.process({}, out, 1);
    adapter.end_render_batch();
    GRAFITE_CHECK(source.calls == 2 && source.position == 5);
    GRAFITE_CHECK(source.begins == 1 && source.ends == 1 && source.anchor == 123);
    GRAFITE_CHECK(stereo(0, 0) == 4 && stereo(1, 0) == 4);
    adapter.process({}, out, 0);
    adapter.process({}, out, 5);
    const std::array<ConstAudioBufferView, 1> unexpected{stereo.view()};
    adapter.process(unexpected, out, 1);
    GRAFITE_CHECK(source.calls == 2 && adapter.invalid_blocks() == 2);
    GRAFITE_CHECK(stereo(0, 0) == 0 && stereo(1, 4) == 0);
    GRAFITE_CHECK(stereo(0, 5) == 123 && stereo(1, 5) == 123);
    GRAFITE_CHECK(router.invalid_blocks() == 0);
}

void safety_chain()
{
    Source source;
    source.constant = true;
    io::OutputProtectionProcessor protection(source, true);
    app::service::OutputMute mute(protection, 4, 4, {}, {1});
    io::OutputChannelRouter router(mute, 1, 4, io::ChannelRouting({0, 0}));
    AudioBuffer stereo(2, 4);
    std::array<AudioBufferView, 1> out{stereo.view()};
    router.process({}, out, 4);
    GRAFITE_CHECK(stereo(0, 0) == 1 && stereo(1, 3) == 1);
    GRAFITE_CHECK(protection.stats().clipped == 4);
    GRAFITE_CHECK(mute.request(true) == 1);
    router.process({}, out, 4);
    for (FrameCount i = 0; i < 4; ++i) {
        const auto expected = static_cast<Sample>(3 - i) / 4;
        GRAFITE_CHECK(stereo(0, i) == expected && stereo(1, i) == expected);
    }
    GRAFITE_CHECK(mute.state().completed_muted && source.position == 8);
    GRAFITE_CHECK(protection.stats().clipped == 8);
}

} // namespace

int main()
{
    mapping_policy();
    routing();
    render_batch();
    silent_input();
    safety_chain();
}
