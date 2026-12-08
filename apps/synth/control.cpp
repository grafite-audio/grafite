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

#ifdef GRAFITED_LOCAL_HTTP
#include "control.hpp"
#include "synth_runtime.hpp"
#include "../common/service/local_http.hpp"
#include "../common/service/json.hpp"
#include "web_assets.hpp"

namespace grafite::app::synth {

using service::http_error;
using service::json_stream;
using service::json_string;
using service::real_number;

HttpResponse queued(FrameIndex adjustment)
{
    return {202, "{\"queued\":true,\"adjustment_frames\":" +
                 std::to_string(adjustment) + "}"};
}

HttpResponse result(ParameterSubmitResult r, FrameIndex adjustment)
{
    switch (r) {
    case ParameterSubmitResult::accepted: return queued(adjustment);
    case ParameterSubmitResult::unknown_id: return http_error(404, "unknown_parameter");
    case ParameterSubmitResult::out_of_range: return http_error(422, "parameter_out_of_range");
    case ParameterSubmitResult::full: return http_error(429, "queue_full");
    case ParameterSubmitResult::out_of_order: return http_error(409, "out_of_order");
    default: return http_error(503, "clock_unavailable_or_out_of_range");
    }
}

HttpResponse result(MidiSubmitResult r, FrameIndex adjustment)
{
    switch (r) {
    case MidiSubmitResult::accepted: return queued(adjustment);
    case MidiSubmitResult::invalid_message: return http_error(422, "invalid_midi");
    case MidiSubmitResult::full: return http_error(429, "queue_full");
    case MidiSubmitResult::out_of_order: return http_error(409, "out_of_order");
    default: return http_error(503, "clock_unavailable_or_out_of_range");
    }
}

// All access to SynthRuntime, including reading the single-consumer
// snapshot and submitting to the application queues, is serialized here
// on the service owner. No socket thread or mutable DSP inspection.
HttpResponse control_request(const Options& o, SynthRuntime& synth,
                             const LocalHttp& http,
                             std::string_view method, std::string_view target,
                             bool& shutdown)
{
    constexpr std::string_view prefix = "/v1/instruments/";
    if (shutdown) return http_error(503, "shutting_down");
    if (method == "GET") {
        if (target == "/") return {200, web::html, "text/html; charset=utf-8"};
        if (target == "/synth.css") return {200, web::css, "text/css; charset=utf-8"};
        if (target == "/synth.js") return {200, web::js, "text/javascript; charset=utf-8"};
        if (target == "/favicon.ico") return http_error(404, "no_favicon");
    }
    if (method == "GET") {
        auto out = json_stream();
        if (target == "/v1/status") {
            out << "{\"api_version\":1,\"running\":true,\"backend\":";
            json_string(out, o.backend);
            out << ",\"rate\":" << rate << ",\"max_block\":" << block
                << ",\"channel\":" << o.channel << ",\"virtual_midi\":"
                << synth.instrument(1).virtual_midi() << ",\"parameter_control\":"
                << synth.instrument(1).parameter_control()
                << ",\"instrument_count\":" << synth.count()
                << ",\"graph_count\":" << synth.host->graph_count()
                << ",\"global_panic\":true,\"panic_pending\":" << synth.panic_pending();
            const auto& transport = http.stats();
            out << ",\"http\":{\"accept_errors\":" << transport.accept_errors
                << ",\"resource_backoffs\":" << transport.resource_backoffs
                << ",\"configure_errors\":" << transport.configure_errors
                << ",\"idle_evictions\":" << transport.idle_evictions
                << ",\"header_timeouts\":" << transport.header_timeouts
                << ",\"response_timeouts\":" << transport.response_timeouts
                << "}}";
            return {200, out.str()};
        }
        if (target == "/v1/instruments") {
            out << "{\"instruments\":[";
            for (unsigned id = 1; id <= synth.count(); ++id) {
                if (id > 1) out << ',';
                const auto& resource = synth.instrument(id);
                out << "{\"id\":" << id << ",\"graph_id\":" << id
                    << ",\"kind\":\"subtractive_synth\",\"name\":";
                json_string(out, synth.count() == 1 ? "GRAFITE Synth" :
                            "GRAFITE Synth " + std::to_string(id));
                out << ",\"voices\":" << resource.voices()
                    << ",\"channel\":" << resource.channel()
                    << ",\"virtual_midi\":" << resource.virtual_midi()
                    << ",\"parameter_control\":" << resource.parameter_control()
                    << ",\"panic_control\":true}";
            }
            out << "]}";
            return {200, out.str()};
        }
    }
    if (method == "POST" && target == "/v1/panic") {
        synth.request_panic();
        return queued(0);
    }
    if (method == "POST" && target == "/v1/shutdown") {
        shutdown = true;
        return {202, "{\"stopping\":true}"};
    }
    if (!target.starts_with(prefix)) return http_error(404, "unknown_endpoint");
    target.remove_prefix(prefix.size());
    const auto slash = target.find('/');
    if (slash == target.npos) return http_error(404, "unknown_endpoint");
    unsigned id = 0;
    try {
        id = number(std::string(target.substr(0, slash)), 1, 0xffffffffu);
    } catch (const std::invalid_argument&) {
        return http_error(404, "unknown_instrument");
    }
    if (id > synth.count()) return http_error(404, "unknown_instrument");
    auto& instrument = synth.instrument(id);
    target.remove_prefix(slash);
    if (method == "GET") {
        auto out = json_stream();
        if (target == "/parameters") {
            out << "{\"parameters\":[";
            bool first = true;
            for (const auto& d : instrument.schema()) {
                if (!first) out << ',';
                first = false;
                out << "{\"id\":" << d.id.value << ",\"key\":";
                json_string(out, d.key);
                out << ",\"label\":";
                json_string(out, d.label);
                out << ",\"unit\":";
                json_string(out, d.unit);
                out << ",\"minimum\":" << d.minimum
                    << ",\"maximum\":" << d.maximum
                    << ",\"default\":" << d.default_value << '}';
            }
            out << "]}";
        } else if (target == "/state") {
            // Sample pending first: a completed acknowledgement acquires
            // the processing owner's prior panic and voice publications.
            const auto pending = synth.panic_pending(id);
            const auto panic = instrument.panic_stats();
            const auto& s = instrument.state();
            out << "{\"panic_pending\":" << pending
                << ",\"panic_batches\":" << panic.batches
                << ",\"panic_discarded_midi\":" << panic.discarded_midi
                << ",\"sequence\":" << s.sequence << ",\"frame_end\":" << s.frame_end
                << ",\"reset\":" << s.reset << ",\"sustain\":" << s.sustain
                << ",\"wheel\":" << s.wheel << ",\"bend\":" << s.bend
                << ",\"master_effective\":" << s.master_gain_effective
                << ",\"mapped_cc\":" << s.mapped_cc
                << ",\"active_tails\":" << s.active_tails
                << ",\"pending_transitions\":" << s.pending_transitions
                << ",\"stolen_debt\":" << s.stolen_debt << ",\"parameters\":[";
            bool first = true;
            for (const auto& p : s.parameters) {
                if (!first) out << ',';
                first = false;
                out << "{\"id\":" << p.id.value << ",\"target\":" << p.target << '}';
            }
            out << "],\"voices\":[";
            first = true;
            for (const auto& v : s.voices) {
                if (!first) out << ',';
                first = false;
                out << "{\"phase\":\"" << (v.phase == dsp::VoicePhase::idle ? "idle" :
                    v.phase == dsp::VoicePhase::releasing ? "releasing" : "active")
                    << "\",\"note\":" << unsigned(v.note)
                    << ",\"velocity\":" << unsigned(v.velocity)
                    << ",\"pressed\":" << v.pressed << ",\"graph_id\":" << v.graph_id
                    << ",\"blend_remaining\":" << v.blend_remaining
                    << ",\"attack_remaining\":" << v.attack_remaining << '}';
            }
            out << "]}";
        } else return http_error(404, "unknown_endpoint");
        return {200, out.str()};
    }
    try {
        constexpr std::string_view param = "/parameters/";
        constexpr std::string_view note = "/notes/";
        if (target.starts_with(param)) {
            if (!instrument.parameter_control()) return http_error(409, "demo_owns_control");
            target.remove_prefix(param.size());
            const auto pos = target.find("?value=");
            if (pos == target.npos) return http_error(400, "missing_value");
            const auto id = number(std::string(target.substr(0, pos)), 1, 0xffffffffu);
            const auto x = real_number(target.substr(pos + 7));
            FrameIndex adjustment = 0;
            const auto r = instrument.set_parameter({id}, x, adjustment);
            return result(r, adjustment);
        }
        if (target == "/panic") {
            synth.request_panic(id);
            return queued(0);
        }
        if (target.starts_with(note)) {
            if (!instrument.virtual_midi()) return http_error(409, "midi_source_occupied");
            // Do not accept new virtual notes before emergency cancellation
            // has completed. Physical MIDI retains its sole producer.
            if (synth.panic_pending(id)) return http_error(409, "panic_pending");
            FrameIndex adjustment = 0;
            target.remove_prefix(note.size());
            const auto pos = target.find("?velocity=");
            if (pos == target.npos) return http_error(400, "missing_velocity");
            const auto n = number(std::string(target.substr(0, pos)), 0, 127);
            const auto v = number(std::string(target.substr(pos + 10)), 0, 127);
            const auto r = instrument.send_midi((v ? 0x90 : 0x80) | (instrument.channel() - 1),
                                           n, v, adjustment);
            return result(r, adjustment);
        }
    } catch (const std::invalid_argument&) {
        return http_error(400, "invalid_argument");
    }
    return http_error(404, "unknown_endpoint");
}

}  // namespace grafite::app::synth
#endif  // GRAFITED_LOCAL_HTTP
