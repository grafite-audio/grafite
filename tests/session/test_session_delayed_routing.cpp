// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#include "../support/check.hpp"

#include <algorithm>
#include <array>
#include <iostream>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "grafite/session/builtin_catalog.hpp"
#include "grafite/session/preset.hpp"
#include "grafite/session/session_file.hpp"

namespace sess = grafite::session;
using namespace grafite;

namespace {

template<class Exception, class F>
void reject(F f, std::string_view expected)
{
    try {
        f();
    } catch (const Exception& error) {
        GRAFITE_CHECK_MSG(std::string_view(error.what()).find(expected) !=
                          std::string_view::npos, error.what());
        return;
    }
    GRAFITE_CHECK(false);
}

std::string replace_one(std::string text, std::string_view before,
                        std::string_view after)
{
    const auto pos = text.find(before);
    GRAFITE_CHECK(pos != std::string::npos);
    text.replace(pos, before.size(), after);
    return text;
}

void check_link(const DomainDelayedAudioLinkDefinition& link,
                FrameCount delay = 79)
{
    GRAFITE_CHECK(link.source.graph == "source" && link.source.port == "out");
    GRAFITE_CHECK(link.destination.graph == "sink" && link.destination.port == "in");
    GRAFITE_CHECK(link.delay_frames == delay);
}

std::vector<Sample> render(sess::BuiltSession& built,
                           std::span<const FrameCount> partition,
                           bool schedule, bool impulse = true)
{
    constexpr FrameCount total = 256;
    AudioBuffer in(1, 64), out(1, 64);
    const std::array<ConstAudioBufferView, 1> inputs{in.view()};
    std::array<AudioBufferView, 1> outputs{out.view()};
    auto& host = *built.runtime.host;
    if (schedule) {
        const auto id = built.resolved.parameter({"source", "control", "gain"}).id;
        GRAFITE_CHECK(built.runtime.event_queues.at("gain_control")->submit(
            2, event::ParameterEvent::make(0, id, 0.25)) ==
            event::SubmitResult::accepted);
    }
    std::vector<Sample> samples;
    std::size_t next = 0;
    for (FrameCount position = 0; position < total;) {
        const auto frames = std::min(partition[next++ % partition.size()],
                                     total - position);
        in.clear();
        for (FrameCount i = 0; i < frames; ++i)
            if (impulse && (position + i == 0 || position + i == 2))
                in(0, i) = 1;
        host.processor().process(inputs, outputs, frames);
        samples.insert(samples.end(), out.channel(0), out.channel(0) + frames);
        position += frames;
    }
    GRAFITE_CHECK(host.stopped_frame_position() == total);
    return samples;
}

void check_response(const std::vector<Sample>& samples,
                    FrameCount delay, Sample first, Sample second)
{
    GRAFITE_CHECK(samples.size() == 256);
    for (FrameCount i = 0; i < samples.size(); ++i)
        GRAFITE_CHECK(samples[i] ==
            (i == delay ? first : i == delay + 2 ? second : 0));
}

void round_trip(const sess::SessionDefinition& d,
                const sess::SessionBuilder& builder,
                const ModuleRegistry& registry)
{
    auto readable = sess::serialize_session(d);
    auto compact = sess::serialize_session(d, sess::JsonStyle::compact);
    auto decoded = sess::deserialize_session(readable);
    auto strict = sess::deserialize_session(compact, registry);
    GRAFITE_CHECK(sess::serialize_session(decoded) == readable);
    GRAFITE_CHECK(sess::serialize_session(strict, sess::JsonStyle::compact) == compact);
    check_link(decoded.delayed_audio_connections.at(0));
    check_link(strict.delayed_audio_connections.at(0));
    GRAFITE_CHECK(strict.audio_connections.empty());
    // Delay declarations retain array order (semantics are checked at build).
    auto ordered = d;
    ordered.delayed_audio_connections.push_back({{"sink", "out"}, {"source", "in"}, 96});
    auto ordered_copy = sess::deserialize_session(sess::serialize_session(ordered));
    GRAFITE_CHECK(ordered_copy.delayed_audio_connections.size() == 2);
    check_link(ordered_copy.delayed_audio_connections[0]);
    GRAFITE_CHECK(ordered_copy.delayed_audio_connections[1].source.graph == "sink");
    GRAFITE_CHECK(ordered_copy.delayed_audio_connections[1].delay_frames == 96);

    constexpr std::array<FrameCount, 1> regular{64};
    constexpr std::array<FrameCount, 4> variable{7, 64, 1, 19};
    constexpr std::array<FrameCount, 1> single{1};
    auto built = builder.build(strict);
    check_link(built.resolved.runtime.domain.delayed_audio_connections.at(0));
    const auto reference = render(built, regular, true);
    check_response(reference, 79, 0.25F, 0.125F);
    GRAFITE_CHECK(built.runtime.event_queues.at("gain_control")->stats().delivered == 1);

    // Independent graph registration order, including destination before
    // producer, and different partitions cannot alter the explicit delay.
    std::reverse(decoded.graphs.begin(), decoded.graphs.end());
    auto reordered = builder.build(decoded);
    GRAFITE_CHECK(render(reordered, variable, true) == reference);
    auto samplewise = builder.build(strict);
    GRAFITE_CHECK(render(samplewise, single, true) == reference);
    // Reset while an impulse is still in the prepared history, before
    // it has reached the delayed output. No queued/transient state persists.
    auto seeded = builder.build(strict);
    AudioBuffer in(1, 64), out(1, 64);
    const std::array<ConstAudioBufferView, 1> inputs{in.view()};
    std::array<AudioBufferView, 1> outputs{out.view()};
    in(0, 0) = 1;
    seeded.runtime.host->processor().process(inputs, outputs, 1);
    GRAFITE_CHECK(out(0, 0) == 0);
    seeded.runtime.host->reset();
    check_response(render(seeded, variable, false, false), 79, 0, 0);

    // A preset controls targets, not the delay line or its history.
    const auto resolved = builder.resolve(d);
    const auto preset = sess::make_preset(resolved, "source", {"quiet", ""},
        {{"source", "control", "gain", 0.25}});
    auto recalled = sess::with_preset(d, builder, "source", preset);
    check_link(recalled.delayed_audio_connections.at(0));
    GRAFITE_CHECK(d.parameter_state.empty());
    auto patched = builder.build(recalled);
    check_response(render(patched, variable, false), 79, 0.125F, 0.125F);
    const auto saved = sess::serialize_session(recalled);
    auto restored = builder.build(sess::deserialize_session(saved, registry));
    check_response(render(restored, regular, false), 79, 0.125F, 0.125F);

    // With no new field the canonical encoding stays compatible.
    auto old = d;
    old.audio_connections = {{{"source", "out"}, {"sink", "in"}}};
    old.delayed_audio_connections.clear();
    auto old_text = sess::serialize_session(old, sess::JsonStyle::compact);
    GRAFITE_CHECK(old_text.find("delayed_audio_connections") == std::string::npos);
    auto old_built = builder.build(sess::deserialize_session(old_text, registry));
    check_response(render(old_built, variable, true), 0, 0.25F, 0.125F);
    auto empty = sess::deserialize_session(replace_one(old_text, "\"format\":",
        "\"delayed_audio_connections\":[],\"format\":"), registry);
    GRAFITE_CHECK(sess::serialize_session(empty, sess::JsonStyle::compact) == old_text);
    std::cout << "session_delayed_frames=79 impulse_first=0.25"
                 " impulse_after_event=0.125 partition_max_error=0\n";
}

void malformed(const sess::SessionDefinition& d, const ModuleRegistry& registry)
{
    const auto canonical = sess::serialize_session(d, sess::JsonStyle::compact);
    const auto bad = [&](std::string_view before, std::string_view after) {
        const auto text = replace_one(canonical, before, after);
        reject<sess::SessionFormatError>([&] { (void)sess::deserialize_session(text); },
                                         "delayed_audio_connections");
        reject<sess::SessionFormatError>([&] { (void)sess::deserialize_session(text, registry); },
                                         "delayed_audio_connections");
    };
    for (const auto* token : {"-1", "79.0", "7.9e1", "\"79\"", "true", "null",
                              "18446744073709551616"})
        bad("\"delay_frames\":79", std::string("\"delay_frames\":") + token);
    bad("\"delay_frames\":79,", "");
    // Duplicate JSON member is a parser error, not a field-path error.
    const auto duplicate = replace_one(canonical, "\"delay_frames\":79",
        "\"delay_frames\":79,\"delay_frames\":80");
    reject<sess::SessionFormatError>([&] { (void)sess::deserialize_session(duplicate); },
                                     "duplicate");
    reject<sess::SessionFormatError>([&] { (void)sess::deserialize_session(duplicate, registry); },
                                     "duplicate");
    bad("\"delay_frames\":79", "\"delay_frames\":79,\"gain\":0.5");
    bad("\"source:out\"", "\"source:out:extra\"");
    bad("\"sink:in\"", "\"sink\"");
    bad("\"delayed_audio_connections\":[", "\"delayed_audio_connections\":null,\"extra\":[");
    auto invalid = d;
    invalid.delayed_audio_connections[0].source.port = "out:extra";
    reject<sess::SessionFormatError>([&] { (void)sess::serialize_session(invalid); },
                                    "delayed_audio_connections");
}

void semantic_validation(const sess::SessionDefinition& d,
                         const sess::SessionBuilder& builder)
{
    const auto bad = [&](auto mutate, std::string_view expected) {
        auto candidate = d;
        mutate(candidate);
        // Well-formed schema can still be semantically invalid.
        auto parsed = sess::deserialize_session(sess::serialize_session(candidate));
        reject<std::invalid_argument>([&] { (void)builder.build(parsed); }, expected);
    };
    const auto delay = [&](FrameCount frames, std::string_view expected) {
        bad([&](auto& x) { x.delayed_audio_connections[0].delay_frames = frames; },
            expected);
    };
    delay(0, "maximum block");
    delay(63, "maximum block");
    delay(max_domain_delay_storage_samples, "storage budget");
    delay(std::numeric_limits<FrameCount>::max(), "storage budget");
    bad([](auto& x) { x.delayed_audio_connections[0].source.graph = "missing"; },
        "wrong-kind boundary");
    bad([](auto& x) { x.delayed_audio_connections[0].source.port = "in"; },
        "wrong-kind boundary");
    bad([](auto& x) { x.delayed_audio_connections[0].destination.port = "out"; },
        "wrong-kind boundary");
    bad([](auto& x) {
        auto& sink = x.graphs[1];
        sink.audio_inputs[0].channels = sink.audio_outputs[0].channels = 2;
        sink.modules[0].config["channels"] = std::int64_t{2};
    }, "channel");
    bad([](auto& x) { x.audio_inputs.push_back({{"conflict", ""}, {"sink", "in"}}); },
        "routed");
    bad([](auto& x) { x.audio_connections.push_back({{"source", "out"}, {"sink", "in"}}); },
        "Duplicate immediate/delayed");
    bad([](auto& x) {
        x.delayed_audio_connections.push_back(x.delayed_audio_connections.front());
        x.delayed_audio_connections.back().delay_frames = 80;
    }, "Duplicate delayed");
    bad([](auto& x) {
        x.delayed_audio_connections.resize(max_domain_delayed_connections + 1,
                                           x.delayed_audio_connections.front());
    }, "Too many delayed");
    bad([](auto& x) {
        x.delayed_audio_connections.front().delay_frames =
            max_domain_delay_storage_samples / 2;
        x.delayed_audio_connections.push_back({{"sink", "out"}, {"source", "in"},
            max_domain_delay_storage_samples / 2});
        x.audio_inputs.clear();
    }, "storage budget");
    bad([](auto& x) {
        x.audio_connections = {{{"source", "out"}, {"sink", "in"}},
                               {{"sink", "out"}, {"source", "in"}}};
        x.delayed_audio_connections.clear();
        x.audio_inputs.clear();
    }, "Cycle");

    // Explicit delayed return is a valid domain cycle, unlike the
    // instantaneous one above. JSON uses identical directions/IDs.
    auto cycle = d;
    cycle.audio_inputs.clear();
    cycle.audio_connections = {{{"sink", "out"}, {"source", "in"}}};
    auto cyclic = builder.build(sess::deserialize_session(sess::serialize_session(cycle)));
    AudioBuffer out(1, 64);
    std::array<AudioBufferView, 1> outputs{out.view()};
    cyclic.runtime.host->processor().process({}, outputs, 64);
    for (FrameCount i = 0; i < 64; ++i) GRAFITE_CHECK(out(0, i) == 0);

    auto self = d;
    self.audio_inputs.clear();
    self.delayed_audio_connections[0].source.graph = "sink";
    auto self_link = builder.build(sess::deserialize_session(sess::serialize_session(self)));
    self_link.runtime.host->processor().process({}, outputs, 64);
    for (FrameCount i = 0; i < 64; ++i) GRAFITE_CHECK(out(0, i) == 0);

    auto minimum = d;
    minimum.delayed_audio_connections[0].delay_frames = 64;
    auto min_built = builder.build(minimum);
    constexpr std::array<FrameCount, 1> blocks{64};
    check_response(render(min_built, blocks, true), 64, 0.25F, 0.125F);
}

} // namespace

int main()
{
    sess::ModuleCatalog catalog;
    sess::register_builtin_provider(catalog);
    const auto& registry = catalog.registry();
    const sess::SessionBuilder builder(registry, catalog.contracts());
    const auto d = sess::load_session("tests/session/fixtures/delayed_route.session.json",
                                      registry);
    round_trip(d, builder, registry);
    malformed(d, registry);
    semantic_validation(d, builder);
}
