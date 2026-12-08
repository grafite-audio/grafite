// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#include "session_service.hpp"
#include "session_runtime.hpp"
#include "session_emergency.hpp"
#include "session_applied_state.hpp"
#include "native_midi_sources.hpp"
#include "session_null_driver.hpp"
#include "../common/audio_meter.hpp"
#include "../common/service/lifecycle.hpp"
#include "../common/service/output_mute.hpp"
#include "grafite/io/output_protection_processor.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <memory>
#include <thread>

#ifdef GRAFITED_LOCAL_HTTP
#include "../common/service/local_http.hpp"
#include "../common/service/json.hpp"
#endif
#ifdef GRAFITED_COREAUDIO
#include "grafite/backend/coreaudio/coreaudio_output_backend.hpp"
#endif
#ifdef GRAFITED_ALSA
#include "grafite/backend/alsa/alsa_playback.hpp"
#endif

namespace grafite::daemon {
namespace {
using namespace grafite::app::service;

#ifdef GRAFITED_LOCAL_HTTP
HttpResponse accepted(FrameIndex adjustment)
{
    return {202, "{\"queued\":true,\"adjustment_frames\":" +
                 std::to_string(adjustment) + "}"};
}

HttpResponse parameter_result(io::ParameterSubmitResult r, FrameIndex adjustment)
{
    using R = io::ParameterSubmitResult;
    switch (r) {
    case R::accepted: return accepted(adjustment);
    case R::unknown_id: return http_error(404, "unknown_or_unbound_parameter");
    case R::out_of_range: return http_error(422, "parameter_out_of_range");
    case R::full: return http_error(429, "queue_full");
    case R::out_of_order: return http_error(409, "out_of_order");
    default: return http_error(503, "clock_unavailable_or_out_of_range");
    }
}

HttpResponse midi_result(io::MidiSubmitResult r, FrameIndex adjustment)
{
    using R = io::MidiSubmitResult;
    switch (r) {
    case R::accepted: return accepted(adjustment);
    case R::invalid_message: return http_error(422, "invalid_midi");
    case R::full: return http_error(429, "queue_full");
    case R::out_of_order: return http_error(409, "out_of_order");
    default: return http_error(503, "clock_unavailable_or_out_of_range");
    }
}

std::vector<std::string_view> split(std::string_view text, char delimiter)
{
    std::vector<std::string_view> parts;
    do {
        const auto pos = text.find(delimiter);
        parts.push_back(text.substr(0, pos));
        if (pos == text.npos) break;
        text.remove_prefix(pos + 1);
    } while (true);
    return parts;
}

HttpResponse request(const Options& o, SessionRuntime& s, OutputMute& mute,
                     SessionEmergency& emergency, SessionAppliedState& applied,
                     const LocalHttp& http,
                     std::string_view method, std::string_view target, bool& shutdown)
{
    if (shutdown) return http_error(503, "shutting_down");
    if (method == "POST" && target == "/v1/shutdown") {
        shutdown = true;
        return {202, "{\"stopping\":true}"};
    }
    if (method == "POST" && (target == "/v1/mute" || target == "/v1/unmute")) {
        const auto id = mute.request(target == "/v1/mute");
        if (!id) return http_error(503, "mute_request_id_exhausted");
        return {202, "{\"queued\":true,\"request_id\":" +
                     std::to_string(*id) + "}"};
    }
    auto out = json_stream();
    if (method == "GET" && target == "/v1/status") {
        out << "{\"api_version\":1,\"mode\":\"session\",\"running\":true,\"backend\":";
        json_string(out, o.backend);
        out << ",\"rate\":" << s.definition.processing.sample_rate
            << ",\"max_block\":" << s.definition.processing.max_block_size
            << ",\"graph_count\":" << s.host().graph_count()
            << ",\"target_kind\":\"requested\",\"global_panic\":false";
        const auto gate = mute.state();
        out << ",\"host_mute\":{\"supported\":true,\"requested_muted\":"
            << (gate.requested_muted ? "true" : "false")
            << ",\"completed_muted\":" << (gate.completed_muted ? "true" : "false")
            << ",\"pending\":" << (gate.pending() ? "true" : "false")
            << ",\"request_id\":" << gate.request_id
            << ",\"completed_id\":" << gate.completed_id << '}';
        if (const auto anchor = s.host().clock().snapshot())
            out << ",\"frame\":" << anchor->frame;
        else out << ",\"frame\":null";
        const auto& stats = http.stats();
        out << ",\"http\":{\"accept_errors\":" << stats.accept_errors
            << ",\"resource_backoffs\":" << stats.resource_backoffs
            << ",\"configure_errors\":" << stats.configure_errors
            << ",\"idle_evictions\":" << stats.idle_evictions
            << ",\"header_timeouts\":" << stats.header_timeouts
            << ",\"response_timeouts\":" << stats.response_timeouts << "}}";
        return {200, out.str()};
    }
    if (method == "GET" && target == "/v1/session") {
        out << "{\"id\":"; json_string(out, s.definition.identity.id);
        out << ",\"label\":"; json_string(out, s.definition.identity.label);
        out << ",\"schema_version\":" << s.definition.schema_version;
        const auto buses = [&](const char* key, const auto& bindings, const auto& widths) {
            out << ",\"" << key << "\":[";
            for (std::size_t i = 0; i < bindings.size(); ++i) {
                if (i) out << ',';
                out << "{\"id\":"; json_string(out, bindings[i].identity.id);
                out << ",\"graph\":"; json_string(out, bindings[i].endpoint.graph);
                out << ",\"port\":"; json_string(out, bindings[i].endpoint.port);
                out << ",\"channels\":" << widths[i] << '}';
            }
            out << ']';
        };
        buses("audio_inputs", s.definition.audio_inputs, s.inputs);
        buses("audio_outputs", s.definition.audio_outputs, s.outputs);
        out << '}';
        return {200, out.str()};
    }
    if (method == "GET" && target == "/v1/graphs") {
        out << "{\"graphs\":[";
        bool first = true;
        for (const auto& g : s.definition.graphs) {
            if (!first) out << ',';
            first = false;
            out << "{\"id\":"; json_string(out, g.identity.id);
            out << ",\"label\":"; json_string(out, g.identity.label);
            out << '}';
        }
        out << "]}";
        return {200, out.str()};
    }
    if (method == "GET" && target == "/v1/queues") {
        out << "{\"queues\":[";
        bool first = true;
        for (const auto& q : s.definition.event_inputs) {
            if (!first) out << ',';
            first = false;
            out << "{\"id\":"; json_string(out, q.identity.id);
            out << ",\"graph\":"; json_string(out, q.input.graph);
            out << ",\"input\":"; json_string(out, q.input.port);
            const auto capabilities =
                s.built.resolved.event_input_capabilities(q.input);
            const char* kind = capabilities.midi
                ? (capabilities.parameter ? "mixed" : "raw_midi")
                : (capabilities.parameter ? "parameter" : "unclassified");
            out << ",\"capacity\":" << q.capacity
                << ",\"kind\":\"" << kind << "\""
                << ",\"capabilities\":{\"midi\":"
                << (capabilities.midi ? "true" : "false")
                << ",\"parameter\":"
                << (capabilities.parameter ? "true" : "false") << "}";
            const auto native = s.native_bindings.find(q.identity.id);
            out << ",\"source\":{\"kind\":";
            if (native != s.native_bindings.end()) {
                json_string(out, "native_midi");
                out << ",\"index\":" << native->second;
            } else if (s.merged_bindings.count(q.identity.id)) {
                json_string(out, "merged");
                out << ",\"indices\":[";
                bool first_index = true;
                for (const auto index : s.merged_indices(q.identity.id)) {
                    if (!first_index) out << ',';
                    first_index = false;
                    out << index;
                }
                out << ']';
            } else {
                json_string(out, (capabilities.midi || capabilities.parameter)
                    ? "service" : "none");
            }
            out << "},\"midi_writable\":"
                << (s.midi.count(q.identity.id) ? "true" : "false")
                << ",\"cancel_supported\":"
                << (emergency.queues.at(q.identity.id)->supported() ? "true" : "false")
                << '}';
        }
        out << "]}";
        return {200, out.str()};
    }

    const auto qmark = target.find('?');
    const auto path = target.substr(0, qmark);
    const auto query = qmark == target.npos ? std::string_view{} :
                       target.substr(qmark + 1);
    const auto parts = split(path, '/');
    const auto operation = [&](SessionEmergency::Slot& slot) -> HttpResponse {
        if (!slot.supported()) return http_error(409, "emergency_unsupported");
        if (method == "POST") {
            const auto id = emergency.request(slot);
            if (!id) return http_error(503, "emergency_request_id_exhausted");
            return {202, "{\"queued\":true,\"request_id\":" +
                         std::to_string(*id) + "}"};
        }
        const auto state = slot.state();
        out << "{\"supported\":true,\"request_id\":" << state.request_id
            << ",\"completed_id\":" << state.completion.completed_id
            << ",\"pending\":" << (state.pending() ? "true" : "false")
            << ",\"batches\":" << state.completion.batches
            << ",\"discarded_events\":" << state.completion.discarded_events << '}';
        return {200, out.str()};
    };
    if (qmark == target.npos && parts.size() == 5 && parts[1] == "v1" &&
        parts[2] == "graphs" && parts[4] == "modules" && method == "GET") {
        const auto group = emergency.modules.find(std::string(parts[3]));
        if (group == emergency.modules.end()) return http_error(404, "unknown_graph");
        out << "{\"modules\":[";
        bool first = true;
        for (const auto& [id, slot] : group->second) {
            if (!first) out << ',';
            first = false;
            out << "{\"id\":"; json_string(out, id);
            out << ",\"panic_supported\":" << (slot->supported() ? "true" : "false")
                << '}';
        }
        out << "]}";
        return {200, out.str()};
    }
    if (qmark == target.npos && (method == "GET" || method == "POST")) {
        if (parts.size() == 7 && parts[1] == "v1" && parts[2] == "graphs" &&
            parts[4] == "modules" && parts[6] == "panic") {
            const auto group = emergency.modules.find(std::string(parts[3]));
            if (group == emergency.modules.end()) return http_error(404, "unknown_graph");
            const auto module = group->second.find(std::string(parts[5]));
            if (module == group->second.end()) return http_error(404, "unknown_module");
            return operation(*module->second);
        }
        if (parts.size() == 5 && parts[1] == "v1" && parts[2] == "queues" &&
            parts[4] == "cancel") {
            const auto queue = emergency.queues.find(std::string(parts[3]));
            if (queue == emergency.queues.end()) return http_error(404, "unknown_queue");
            return operation(*queue->second);
        }
    }
    if (parts.size() == 5 && parts[1] == "v1" && parts[2] == "graphs" &&
        parts[4] == "parameters" && method == "GET" && qmark == target.npos) {
        const std::string graph(parts[3]);
        if (!s.built.runtime.bindings.graphs.count(graph))
            return http_error(404, "unknown_graph");
        const auto& snapshot = applied.read();
        out << "{\"target_kind\":\"requested\",\"applied_sequence\":"
            << snapshot.sequence << ",\"applied_frame_end\":";
        if (snapshot.sequence) out << snapshot.frame_end;
        else out << "null";
        out << ",\"parameters\":[";
        bool first = true;
        for (const auto& [address, d] : s.built.resolved.parameters) {
            if (std::get<0>(address) != graph) continue;
            if (!first) out << ',';
            first = false;
            out << "{\"input\":"; json_string(out, std::get<1>(address));
            out << ",\"key\":"; json_string(out, d.key);
            out << ",\"label\":"; json_string(out, d.label);
            out << ",\"unit\":"; json_string(out, d.unit);
            out << ",\"minimum\":" << d.minimum << ",\"maximum\":" << d.maximum
                << ",\"default\":" << d.default_value
                << ",\"requested\":" << s.requested.at(address)
                << ",\"writable\":" << (s.built.resolved.parameter_queue(address) != nullptr)
                << ",\"applied\":";
            if (const auto value = applied.value(snapshot, address)) out << *value;
            else out << "null";
            out << '}';
        }
        out << "]}";
        return {200, out.str()};
    }
    if (method == "POST" && parts.size() == 7 && parts[1] == "v1" &&
        parts[2] == "graphs" && parts[4] == "parameters") {
        if (!query.starts_with("value="))
            return http_error(400, "missing_value");
        try {
            const auto value = real_number(query.substr(6));
            FrameIndex adjustment = 0;
            const auto r = s.set_parameter(
                {std::string(parts[3]), std::string(parts[5]), std::string(parts[6])},
                value, adjustment);
            return parameter_result(r, adjustment);
        } catch (const std::invalid_argument&) {
            return http_error(400, "invalid_argument");
        }
    }
    if (method == "POST" && parts.size() == 5 && parts[1] == "v1" &&
        parts[2] == "queues" && parts[4] == "midi") {
        const std::string id(parts[3]);
        if (s.native_bindings.count(id))
            return http_error(409, "native_midi_queue_owned");
        const auto found = s.midi.find(id);
        if (found == s.midi.end())
            return http_error(404, "unknown_or_non_midi_queue");
        // Explicit raw short messages, 1..3 decimal bytes. TimedMidiInput
        // validates status, length and data bytes. No SysEx or running status.
        if (!query.starts_with("bytes=")) return http_error(400, "missing_bytes");
        try {
            const auto tokens = split(query.substr(6), ',');
            if (tokens.empty() || tokens.size() > 3)
                return http_error(400, "invalid_argument");
            std::array<std::uint8_t, 3> bytes{};
            for (std::size_t i = 0; i < tokens.size(); ++i)
                bytes[i] = static_cast<std::uint8_t>(
                    number(std::string(tokens[i]), 0, 255));
            FrameIndex adjustment = 0;
            const auto r = found->second->submit_arrival(io::monotonic_now(),
                std::span<const std::uint8_t>(bytes.data(), tokens.size()),
                adjustment);
            return midi_result(r, adjustment);
        } catch (const std::invalid_argument&) {
            return http_error(400, "invalid_argument");
        }
    }
    return http_error(404, "unknown_endpoint");
}
#endif

template<class Driver, class Finished, class Report>
int run(const Options& o, SessionRuntime& s, app::Meter& meter,
        io::OutputProtectionProcessor& protection, OutputMute& mute,
        SessionEmergency& emergency, SessionAppliedState& applied,
        const NativeMidiSources::Inventory* inventory,
        std::unique_ptr<Driver> driver, Finished finished, Report report
#ifdef GRAFITED_LOCAL_HTTP
        , LocalHttp* http
#endif
        )
{
    runtime::RuntimeSession<Driver> session(s.host(), std::move(driver));
    session.start();
    wait_for_clock(s.host(), [&] { return finished(session.driver()); });
    if (stopping()) { session.stop(); return 0; }
    NativeMidiSources native(s.native_bindings, s.merged_bindings,
                             s.native_midi, inventory);
    std::cout << "grafited ready mode=session backend=" << o.backend
              << " graphs=" << s.host().graph_count()
              << " rate=" << s.definition.processing.sample_rate
              << " block=" << s.definition.processing.max_block_size
              << " input_buses=" << s.inputs.size()
              << " output_buses=" << s.outputs.size() << std::endl;
    const auto loop = control_loop(o, s.host(), "grafited",
        [&] { return finished(session.driver()); },
        [](const auto& anchor) {
            if (anchor) std::cout << "session_frame=" << anchor->frame << std::endl;
        }
#ifdef GRAFITED_LOCAL_HTTP
        , http, [&](const LocalHttp& transport, auto method, auto target, bool& shutdown) {
            return request(o, s, mute, emergency, applied, transport,
                           method, target, shutdown);
        }
#endif
        );
    bool healthy = native.stop() && loop.healthy;
    session.stop();
    const auto stats = protection.stats();
    healthy = report(session.driver()) && healthy &&
              !stats.invalid_blocks && !mute.invalid_blocks() &&
              !stats.nonfinite && !meter.nonfinite &&
              s.host().stopped_frame_position() != 0;
    event::EventDrainStats events{};
    const auto accumulate = [&](const auto& queues) {
        for (const auto& [id, queue] : queues) {
            (void)id;
            const auto q = queue->stats();
            events.delivered += q.delivered;
            events.late += q.late;
            events.dropped += q.dropped;
        }
    };
    accumulate(s.built.runtime.event_queues);
    accumulate(s.merged_queues);
    healthy = healthy && !events.dropped;
    std::cout << "grafited stopped mode=session frames=" << s.host().stopped_frame_position()
              << " events_delivered=" << events.delivered
              << " events_late=" << events.late << " events_dropped=" << events.dropped
              << " nonfinite=" << meter.nonfinite << " peak=" << meter.peak
              << " output_clipped=" << stats.clipped
              << " output_nonfinite_replaced=" << stats.nonfinite
              << " mute_invalid_blocks=" << mute.invalid_blocks()
              << " mute_pending=" << mute.state().pending()
              << " output_invalid_blocks=" << stats.invalid_blocks
              << " healthy=" << healthy << '\n';
    healthy = healthy && !loop.http_degraded;
    // Do not overwrite a saved project after processing/transport failure.
    if (healthy && o.save_session_file) {
        s.save(*o.save_session_file);
        std::cout << "grafited session saved\n";
    }
    return healthy ? 0 : 1;
}

}  // namespace

int launch_session(const Options& o
#ifdef GRAFITED_LOCAL_HTTP
                   , LocalHttp* listener
#endif
                   )
{
    auto exclusive = o.midi_sources;
    auto merged = o.merged_midi_sources;
    std::optional<NativeMidiSources::Inventory> inventory;
    if (!o.configured_midi.empty()) {
        inventory = NativeMidiSources::enumerate();
        for (const auto& binding : o.configured_midi) {
            const auto index = app::service::host_config::resolve(binding.source, *inventory);
            if (binding.merged) merged.emplace(binding.queue, index);
            else if (!exclusive.emplace(binding.queue, index).second)
                throw std::invalid_argument("Duplicate MIDI queue binding");
        }
    }
    SessionRuntime s(*o.session_file, std::move(exclusive), std::move(merged));
    const auto* selected = inventory ? &*inventory : nullptr;
    const auto spec = s.definition.processing;
    SessionEmergency emergency(s);
    SessionAppliedState applied(s, emergency,
        static_cast<FrameCount>(std::ceil(0.05 * spec.sample_rate)));
    app::Meter meter(applied);
    io::OutputProtectionProcessor protection(meter, o.protect_output);
    OutputMute mute(protection, spec.max_block_size,
        static_cast<FrameCount>(std::ceil(0.005 * spec.sample_rate)),
        s.inputs, s.outputs);
    if (o.backend == "null") {
        return run(o, s, meter, protection, mute, emergency, applied, selected,
            std::make_unique<SessionNullDriver>(mute, s.inputs, s.outputs, spec),
            [](const auto&) { return false; }, [](const auto&) { return true; }
#ifdef GRAFITED_LOCAL_HTTP
            , listener
#endif
            );
    }
    if (!s.inputs.empty() || s.outputs != std::vector<ChannelCount>{2})
        throw std::invalid_argument("Native session playback requires no input buses and one stereo output");
#ifdef GRAFITED_COREAUDIO
    if (o.backend == "coreaudio") {
        return run(o, s, meter, protection, mute, emergency, applied, selected,
            std::make_unique<io::CoreAudioOutputBackend>(mute,
                spec.sample_rate, spec.max_block_size),
            [](const auto&) { return false; },
            [](const auto& d) { return !d.diagnostics().invalid_output_callbacks; }
#ifdef GRAFITED_LOCAL_HTTP
            , listener
#endif
            );
    }
#endif
#ifdef GRAFITED_ALSA
    if (o.backend == "alsa") {
        if (spec.sample_rate != static_cast<unsigned>(spec.sample_rate))
            throw std::invalid_argument("ALSA requires an integer sample rate");
        io::alsa::PcmConfig config;
        config.device = o.pcm;
        config.channels = 2;
        config.sample_rate = static_cast<unsigned>(spec.sample_rate);
        const auto [period, buffer] = alsa_sizes(o, spec.max_block_size);
        config.period_frames = period;
        config.buffer_frames = buffer;
        return run(o, s, meter, protection, mute, emergency, applied, selected,
            std::make_unique<io::alsa::AlsaPlayback>(config, mute,
                spec.max_block_size, std::nullopt),
            [](const auto& d) { return d.transfer_finished(); },
            [](const auto& d) {
                const auto a = d.diagnostics();
                std::cout << "alsa_xruns=" << a.xruns << " alsa_error=" << a.error
                          << " alsa_cleanup_error=" << a.cleanup_error << '\n';
                return !a.error && !a.cleanup_error;
            }
#ifdef GRAFITED_LOCAL_HTTP
            , listener
#endif
            );
    }
#endif
    throw std::logic_error("Backend unavailable");
}

}  // namespace grafite::daemon
