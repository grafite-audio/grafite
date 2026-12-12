// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#include "session_service.hpp"
#include "session_runtime.hpp"
#include "session_control.hpp"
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
#include "session_v2.hpp"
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
HttpResponse control_error(ControlError error)
{
    using E = ControlError;
    switch (error) {
    case E::unknown_parameter: return http_error(404, "unknown_or_unbound_parameter");
    case E::parameter_out_of_range: return http_error(422, "parameter_out_of_range");
    case E::invalid_midi: return http_error(422, "invalid_midi");
    case E::queue_full: return http_error(429, "queue_full");
    case E::out_of_order: return http_error(409, "out_of_order");
    case E::clock_unavailable:
    case E::timestamp_out_of_range:
        return http_error(503, "clock_unavailable_or_out_of_range");
    case E::native_midi_owned: return http_error(409, "native_midi_queue_owned");
    case E::unknown_or_non_midi_queue: return http_error(404, "unknown_or_non_midi_queue");
    case E::unknown_graph: return http_error(404, "unknown_graph");
    case E::unknown_module: return http_error(404, "unknown_module");
    case E::unknown_queue: return http_error(404, "unknown_queue");
    case E::emergency_unsupported: return http_error(409, "emergency_unsupported");
    case E::emergency_id_exhausted: return http_error(503, "emergency_request_id_exhausted");
    case E::mute_id_exhausted: return http_error(503, "mute_request_id_exhausted");
    // Internal admission errors are not produced by legacy v1 commands.
    case E::stale_generation: return http_error(409, "stale_generation");
    case E::stale_clock_epoch: return http_error(409, "stale_clock_epoch");
    case E::schedule_too_early: return http_error(422, "schedule_too_early");
    case E::schedule_beyond_horizon: return http_error(422, "schedule_beyond_horizon");
    // Ledger outcomes remain internal until the new adapter is introduced.
    case E::malformed_command: return http_error(400, "malformed_command");
    case E::unknown_stream: return http_error(404, "unknown_stream");
    case E::stream_limit: return http_error(429, "stream_limit");
    case E::stream_id_exhausted: return http_error(503, "stream_id_exhausted");
    case E::invalid_sequence: return http_error(400, "invalid_sequence");
    case E::sequence_gap: return http_error(409, "sequence_gap");
    case E::sequence_conflict: return http_error(409, "sequence_conflict");
    case E::outcome_expired: return http_error(409, "outcome_expired");
    case E::admission_indeterminate: return http_error(503, "admission_indeterminate");
    case E::stream_faulted: return http_error(503, "stream_faulted");
    }
    throw std::logic_error("Unknown control error");
}

HttpResponse response(QueuedEvent event)
{
    return {202, "{\"queued\":true,\"adjustment_frames\":" +
                 std::to_string(event.adjustment_frames) + "}"};
}

HttpResponse response(OperationReceipt receipt)
{
    return {202, "{\"queued\":true,\"request_id\":" +
                 std::to_string(receipt.request_id) + "}"};
}

HttpResponse response(EmergencyState state)
{
    auto out = json_stream();
    out << "{\"supported\":true,\"request_id\":" << state.request_id
        << ",\"completed_id\":" << state.completed_id
        << ",\"pending\":" << (state.pending() ? "true" : "false")
        << ",\"batches\":" << state.batches
        << ",\"discarded_events\":" << state.discarded_events << '}';
    return {200, out.str()};
}

template<class T>
HttpResponse control_response(const ControlResult<T>& result)
{
    if (const auto* error = std::get_if<ControlError>(&result))
        return control_error(*error);
    return response(std::get<T>(result));
}

const char* queue_kind(QueueKind kind)
{
    switch (kind) {
    case QueueKind::raw_midi: return "raw_midi";
    case QueueKind::parameter: return "parameter";
    case QueueKind::mixed: return "mixed";
    case QueueKind::unclassified: return "unclassified";
    }
    throw std::logic_error("Unknown queue kind");
}

const char* queue_source(QueueSource source)
{
    switch (source) {
    case QueueSource::service: return "service";
    case QueueSource::none: return "none";
    case QueueSource::native_midi: return "native_midi";
    case QueueSource::merged: return "merged";
    }
    throw std::logic_error("Unknown queue source");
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

HttpResponse request(std::string_view backend, SessionControl& control,
                     const LocalHttp& http,
                     std::string_view method, std::string_view target,
                     std::string_view body, bool& shutdown)
{
    if (shutdown) return http_error(503, "shutting_down");
    if (target.starts_with("/v2/")) return v2::request(control, method, target, body);
    if (!body.empty()) return http_error(400, "request_body_not_supported");
    if (method == "POST" && target == "/v1/shutdown") {
        shutdown = true;
        return {202, "{\"stopping\":true}"};
    }
    if (method == "POST" && (target == "/v1/mute" || target == "/v1/unmute")) {
        return control_response(control.request_mute(target == "/v1/mute"));
    }
    auto out = json_stream();
    if (method == "GET" && target == "/v1/status") {
        const auto status = control.status();
        out << "{\"api_version\":1,\"mode\":\"session\",\"running\":true,\"backend\":";
        json_string(out, backend);
        out << ",\"rate\":" << status.sample_rate
            << ",\"max_block\":" << status.max_block
            << ",\"graph_count\":" << status.graph_count
            << ",\"target_kind\":\"requested\",\"global_panic\":false";
        const auto& gate = status.mute;
        out << ",\"host_mute\":{\"supported\":true,\"requested_muted\":"
            << (gate.requested_muted ? "true" : "false")
            << ",\"completed_muted\":" << (gate.completed_muted ? "true" : "false")
            << ",\"pending\":" << (gate.pending() ? "true" : "false")
            << ",\"request_id\":" << gate.request_id
            << ",\"completed_id\":" << gate.completed_id << '}';
        if (status.frame)
            out << ",\"frame\":" << *status.frame;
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
        const auto info = control.describe_session();
        out << "{\"id\":"; json_string(out, info.id);
        out << ",\"label\":"; json_string(out, info.label);
        out << ",\"schema_version\":" << info.schema_version;
        const auto buses = [&](const char* key, const auto& bindings) {
            out << ",\"" << key << "\":[";
            bool first = true;
            for (const auto& bus : bindings) {
                if (!first) out << ',';
                first = false;
                out << "{\"id\":"; json_string(out, bus.id);
                out << ",\"graph\":"; json_string(out, bus.graph);
                out << ",\"port\":"; json_string(out, bus.port);
                out << ",\"channels\":" << bus.channels << '}';
            }
            out << ']';
        };
        buses("audio_inputs", info.audio_inputs);
        buses("audio_outputs", info.audio_outputs);
        out << '}';
        return {200, out.str()};
    }
    if (method == "GET" && target == "/v1/graphs") {
        out << "{\"graphs\":[";
        bool first = true;
        for (const auto& g : control.graphs()) {
            if (!first) out << ',';
            first = false;
            out << "{\"id\":"; json_string(out, g.id);
            out << ",\"label\":"; json_string(out, g.label);
            out << '}';
        }
        out << "]}";
        return {200, out.str()};
    }
    if (method == "GET" && target == "/v1/queues") {
        out << "{\"queues\":[";
        bool first = true;
        for (const auto& q : control.queues()) {
            if (!first) out << ',';
            first = false;
            out << "{\"id\":"; json_string(out, q.id);
            out << ",\"graph\":"; json_string(out, q.graph);
            out << ",\"input\":"; json_string(out, q.input);
            out << ",\"capacity\":" << q.capacity
                << ",\"kind\":\"" << queue_kind(q.kind) << "\""
                << ",\"capabilities\":{\"midi\":"
                << (q.midi ? "true" : "false")
                << ",\"parameter\":"
                << (q.parameter ? "true" : "false") << "}";
            out << ",\"source\":{\"kind\":";
            json_string(out, queue_source(q.source));
            if (q.source == QueueSource::native_midi) {
                out << ",\"index\":" << q.native_indices.at(0);
            } else if (q.source == QueueSource::merged) {
                out << ",\"indices\":[";
                bool first_index = true;
                for (const auto index : q.native_indices) {
                    if (!first_index) out << ',';
                    first_index = false;
                    out << index;
                }
                out << ']';
            }
            out << "},\"midi_writable\":"
                << (q.midi_writable ? "true" : "false")
                << ",\"cancel_supported\":"
                << (q.cancel_supported ? "true" : "false")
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
    if (qmark == target.npos && parts.size() == 5 && parts[1] == "v1" &&
        parts[2] == "graphs" && parts[4] == "modules" && method == "GET") {
        const auto result = control.modules(std::string(parts[3]));
        if (const auto* error = std::get_if<ControlError>(&result))
            return control_error(*error);
        out << "{\"modules\":[";
        bool first = true;
        for (const auto& module : std::get<std::vector<ModuleDescriptor>>(result)) {
            if (!first) out << ',';
            first = false;
            out << "{\"id\":"; json_string(out, module.id);
            out << ",\"panic_supported\":" << (module.panic_supported ? "true" : "false")
                << '}';
        }
        out << "]}";
        return {200, out.str()};
    }
    if (qmark == target.npos && (method == "GET" || method == "POST")) {
        if (parts.size() == 7 && parts[1] == "v1" && parts[2] == "graphs" &&
            parts[4] == "modules" && parts[6] == "panic") {
            const std::string graph(parts[3]), module(parts[5]);
            if (method == "POST")
                return control_response(control.request_panic(graph, module));
            return control_response(control.panic_state(graph, module));
        }
        if (parts.size() == 5 && parts[1] == "v1" && parts[2] == "queues" &&
            parts[4] == "cancel") {
            const std::string queue(parts[3]);
            if (method == "POST")
                return control_response(control.request_cancel(queue));
            return control_response(control.cancel_state(queue));
        }
    }
    if (parts.size() == 5 && parts[1] == "v1" && parts[2] == "graphs" &&
        parts[4] == "parameters" && method == "GET" && qmark == target.npos) {
        const auto result = control.parameters(std::string(parts[3]));
        if (const auto* error = std::get_if<ControlError>(&result))
            return control_error(*error);
        const auto& snapshot = std::get<GraphParameters>(result);
        out << "{\"target_kind\":\"requested\",\"applied_sequence\":"
            << snapshot.applied_sequence << ",\"applied_frame_end\":";
        if (snapshot.applied_frame_end) out << *snapshot.applied_frame_end;
        else out << "null";
        out << ",\"parameters\":[";
        bool first = true;
        for (const auto& d : snapshot.parameters) {
            if (!first) out << ',';
            first = false;
            out << "{\"input\":"; json_string(out, d.input);
            out << ",\"key\":"; json_string(out, d.key);
            out << ",\"label\":"; json_string(out, d.label);
            out << ",\"unit\":"; json_string(out, d.unit);
            out << ",\"minimum\":" << d.minimum << ",\"maximum\":" << d.maximum
                << ",\"default\":" << d.default_value
                << ",\"requested\":" << d.requested
                << ",\"writable\":" << d.writable
                << ",\"applied\":";
            if (d.applied) out << *d.applied;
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
            return control_response(control.set_parameter(
                {std::string(parts[3]), std::string(parts[5]), std::string(parts[6])},
                value));
        } catch (const std::invalid_argument&) {
            return http_error(400, "invalid_argument");
        }
    }
    if (method == "POST" && parts.size() == 5 && parts[1] == "v1" &&
        parts[2] == "queues" && parts[4] == "midi") {
        const std::string id(parts[3]);
        if (const auto error = control.midi_access(id))
            return control_error(*error);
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
            return control_response(control.midi(id,
                std::span<const std::uint8_t>(bytes.data(), tokens.size())));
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
#ifdef GRAFITED_LOCAL_HTTP
    // Independent of the discovery descriptor and bearer, including
    // explicit-token mode. Generate before starting the processing owner.
    SessionControl control(s, emergency, applied, mute, discovery::random_hex(16));
#endif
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
        , http, [&](const LocalHttp& transport, auto method, auto target,
                      auto body, bool& shutdown) {
            return request(o.backend, control, transport,
                           method, target, body, shutdown);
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
