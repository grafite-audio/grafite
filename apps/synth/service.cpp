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

#include "service.hpp"
#include "../common/service/lifecycle.hpp"
#include "synth_runtime.hpp"
#include "null_driver.hpp"
#include "grafite/io/output_protection_processor.hpp"

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <thread>

#ifdef GRAFITED_LOCAL_HTTP
#include "control.hpp"
#include "../common/service/local_http.hpp"
#endif

#ifdef GRAFITED_COREAUDIO
#include "grafite/backend/coreaudio/coreaudio_output_backend.hpp"
#endif
#ifdef GRAFITED_COREMIDI
#include "grafite/backend/coremidi/coremidi_input.hpp"
#endif
#ifdef GRAFITED_ALSA
#include "grafite/backend/alsa/alsa_playback.hpp"
#include "grafite/backend/alsa/alsa_midi_input.hpp"
#endif

namespace grafite::app::synth {

namespace {
using namespace grafite::app::service;

#ifdef GRAFITED_LOCAL_HTTP
bool public_asset(std::string_view target) noexcept
{
    return target == "/" || target == "/synth.css" ||
           target == "/synth.js" || target == "/favicon.ico";
}
#endif

struct NoMidi { void stop() noexcept {} };

template <typename Driver, typename OpenMidi, typename Finished, typename Report>
int run_live(const Options& o, SynthRuntime& synth, Meter& meter,
             OutputProtectionProcessor& protection,
             std::unique_ptr<Driver> driver, OpenMidi open_midi,
             Finished finished, Report report
#ifdef GRAFITED_LOCAL_HTTP
             , LocalHttp* http
#endif
             )
{
    RuntimeSession<Driver> session(*synth.host, std::move(driver));
    session.start();
    wait_for_clock(*synth.host, [&] { return finished(session.driver()); });
    // MIDI source lifetime ends before the session/host even on exceptions.
    auto midi = stopping() ? decltype(open_midi()){} : open_midi();
    std::cout << "grafite_synth ready backend=" << o.backend << " voices=" << o.voices
              << " instruments=" << synth.count() << " graphs=" << synth.host->graph_count()
              << " rate=" << rate << " block=" << block
              << " output_protection=" << (o.protect_output ? "on" : "off")
              << " midi=" << (o.has_midi() ? "physical" : o.demo ? "demo" : o.listen ? "virtual" : "none")
              << std::endl;
    const auto loop = control_loop(o, *synth.host, "grafite_synth",
        [&] { return finished(session.driver()); },
        [&](const auto&) { synth.report_state(); }
#ifdef GRAFITED_LOCAL_HTTP
        , http, [&](const LocalHttp& transport, auto method, auto target, bool& shutdown) {
            return control_request(o, synth, transport, method, target, shutdown);
        }
#endif
        );
    bool healthy = loop.healthy;
    if (midi) midi->stop();
    session.stop();
    const auto safety = protection.stats();
    healthy = report(session.driver(), midi.get()) && healthy &&
              !safety.invalid_blocks && !meter.nonfinite;
    const auto m = synth.midi_stats();
    const auto p = synth.parameter_stats();
    PanicStatistics panic{};
    for (unsigned id = 1; id <= synth.count(); ++id) {
        const auto stats = synth.instrument(id).panic_stats();
        panic.batches += stats.batches;
        panic.discarded_midi += stats.discarded_midi;
    }
    std::cout << "grafite_synth stopped frames=" << synth.host->stopped_frame_position()
              << " midi_delivered=" << m.delivered << " midi_late=" << m.late
              << " midi_dropped=" << m.dropped << " parameter_delivered=" << p.delivered
              << " parameter_late=" << p.late << " parameter_dropped=" << p.dropped
              << " panic_batches=" << panic.batches
              << " panic_discarded_midi=" << panic.discarded_midi
              << " panic_pending=" << synth.panic_pending()
              << " nonfinite=" << meter.nonfinite << " peak=" << meter.peak
              << " output_clipped=" << safety.clipped
              << " output_nonfinite_replaced=" << safety.nonfinite
              << " output_invalid_blocks=" << safety.invalid_blocks
              << " healthy=" << healthy << '\n';
    if (loop.http_degraded) return 1;
    // Shutdown stops playback immediately: scheduled future events need not
    // drain, and live keys need not be released. No false all-idle guarantee.
    return healthy && !meter.nonfinite && !m.dropped && !p.dropped ? 0 : 1;
}

}  // namespace

int launch(const Options& o)
{
    install_handlers();
#ifdef GRAFITED_LOCAL_HTTP
    std::optional<LocalHttp> http;
    open_listener(http, o, "grafite_synth", public_asset);
    auto* listener = http ? &*http : nullptr;
#endif
    SynthRuntime synth(o);
    if (o.demo) synth.instrument(1).schedule_demo(o.channel, o.gain);
    PanicProcessor emergency(synth);
    Meter meter(emergency);
    OutputProtectionProcessor protection(meter, o.protect_output);
    if (o.backend == "null") {
        return run_live(o, synth, meter, protection,
            std::make_unique<NullDriver>(protection, 2, block, rate),
            [] { return std::unique_ptr<NoMidi>{}; },
            [](const auto&) { return false; },
            [](const auto&, const auto*) { return true; }
#ifdef GRAFITED_LOCAL_HTTP
            , listener
#endif
            );
    }
#ifdef GRAFITED_COREAUDIO
    if (o.backend == "coreaudio") {
#ifdef GRAFITED_COREMIDI
        using Midi = backend::coremidi::CoreMidiInput;
        const auto open_midi = [&]() -> std::unique_ptr<Midi> {
            if (!o.has_midi()) return {};
            const auto available = backend::coremidi::sources();
            const auto index = o.configured_midi ?
                host_config::resolve(*o.configured_midi, available) :
                *o.midi;
            if (index >= available.size())
                throw std::invalid_argument("Invalid CoreMIDI source index");
            const auto& source = available[index];
            auto input = std::make_unique<Midi>(source.endpoint, *synth.instrument(1).timed);
            std::cout << "midi_source_index=" << index
                      << " midi_source_name=" << std::quoted(source.name)
                      << " coremidi_endpoint=" << source.endpoint << std::endl;
            return input;
        };
        const auto report = [](const CoreAudioOutputBackend& d, const Midi* m) {
            const auto a = d.diagnostics();
            if (m) {
                const auto s = m->stats();
                std::cout << "midi_callbacks=" << s.callbacks
                          << " midi_busy_callbacks=" << s.busy_callbacks
                          << " midi_busy_packets=" << s.busy_packets
                          << " midi_closed_callbacks=" << s.closed_callbacks
                          << " midi_closed_packets=" << s.closed_packets
                          << " midi_packets=" << s.packets.packets
                          << " midi_bytes=" << s.packets.bytes
                          << " midi_fallback_packets=" << s.packets.fallback_packets
                          << " midi_messages=" << s.packets.messages
                          << " midi_accepted=" << s.packets.accepted
                          << " midi_invalid=" << s.packets.invalid_message
                          << " midi_clock_unavailable=" << s.packets.clock_unavailable
                          << " midi_time_range=" << s.packets.timestamp_out_of_range
                          << " midi_full=" << s.packets.full
                          << " midi_out_of_order=" << s.packets.out_of_order
                          << " midi_timing_adjustments=" << s.packets.timing_adjustments
                          << " midi_max_adjustment_frames=" << s.packets.max_adjustment_frames
                          << " midi_native_timestamp_regressions=" << s.packets.native_timestamp_regressions
                          << " midi_malformed=" << s.packets.malformed
                          << " midi_skipped_sysex_bytes=" << s.packets.skipped_sysex_bytes
                          << " midi_orphan_data_bytes=" << s.packets.orphan_data_bytes
                          << " midi_cleanup_errors=" << s.cleanup_errors << '\n';
                if (!s.callbacks)
                    std::cerr << "No CoreMIDI callbacks observed; check the selected source if MIDI was expected.\n";
                else if (!s.packets.accepted)
                    std::cerr << "No MIDI messages accepted; inspect input counters.\n";
                if (s.cleanup_errors || s.busy_callbacks || s.packets.full ||
                    s.packets.out_of_order || s.packets.invalid_message ||
                    s.packets.clock_unavailable || s.packets.timestamp_out_of_range)
                    return false;
            }
            return !a.invalid_output_callbacks;
        };
#else
        const auto open_midi = [] { return std::unique_ptr<NoMidi>{}; };
        const auto report = [](const CoreAudioOutputBackend& d, const NoMidi*) {
            return !d.diagnostics().invalid_output_callbacks;
        };
#endif
        return run_live(o, synth, meter, protection,
            std::make_unique<CoreAudioOutputBackend>(protection, rate, block),
            open_midi, [](const auto&) { return false; }, report
#ifdef GRAFITED_LOCAL_HTTP
            , listener
#endif
            );
    }
#endif
#ifdef GRAFITED_ALSA
    if (o.backend == "alsa") {
        using Midi = backend::alsa::AlsaMidiInput;
        io::alsa::PcmConfig config;
        config.device = o.pcm;
        config.sample_rate = static_cast<unsigned>(rate);
        const auto [period, buffer] = alsa_sizes(o, block);
        config.period_frames = period;
        config.buffer_frames = buffer;
        const auto open_midi = [&]() -> std::unique_ptr<Midi> {
            if (!o.has_midi()) return {};
            const auto available = backend::alsa::midi_sources();
            const auto index = o.configured_midi ?
                host_config::resolve(*o.configured_midi, available) :
                *o.midi;
            if (index >= available.size())
                throw std::invalid_argument("Invalid ALSA MIDI source index");
            const auto& source = available[index];
            auto input = std::make_unique<Midi>(source.address, *synth.instrument(1).timed);
            std::cout << "midi_source_index=" << index
                      << " midi_source_name=" << std::quoted(source.name)
                      << " alsa_address=" << source.address.client
                      << ':' << source.address.port << std::endl;
            return input;
        };
        return run_live(o, synth, meter, protection,
            std::make_unique<io::alsa::AlsaPlayback>(config, protection, block, std::nullopt),
            open_midi, [](const auto& d) { return d.transfer_finished(); },
            [](const auto& d, const Midi* m) {
                const auto a = d.diagnostics();
                std::cout << "alsa_xruns=" << a.xruns << " alsa_error=" << a.error
                          << " alsa_cleanup_error=" << a.cleanup_error << '\n';
                if (m) {
                    const auto s = m->stats();
                    std::cout << "midi_received=" << s.received
                              << " midi_unsupported=" << s.unsupported
                              << " midi_invalid=" << s.invalid
                              << " midi_foreign=" << s.foreign
                              << " midi_arrival_timestamps=" << s.arrival_timestamps
                              << " midi_accepted=" << s.accepted
                              << " midi_clock_unavailable=" << s.clock_unavailable
                              << " midi_time_range=" << s.time_range
                              << " midi_full=" << s.full
                              << " midi_out_of_order=" << s.out_of_order
                              << " midi_overruns=" << s.overruns
                              << " midi_timing_adjustments=" << s.timing_adjustments
                              << " midi_max_adjustment_frames=" << s.max_adjustment_frames
                              << " midi_last_rejected_status=" << s.last_rejected_status
                              << " midi_last_rejected_data1=" << s.last_rejected_data1
                              << " midi_last_rejected_data2=" << s.last_rejected_data2
                              << " midi_cleanup_errors=" << s.cleanup_errors
                              << " midi_error=" << s.error << '\n';
                    if (!s.received)
                        std::cerr << "No ALSA MIDI events observed; check the selected source if MIDI was expected.\n";
                    else if (!s.accepted)
                        std::cerr << "No MIDI messages accepted; inspect input counters.\n";
                    if (s.error || s.cleanup_errors || s.full || s.out_of_order ||
                        s.overruns || s.invalid || s.clock_unavailable || s.time_range)
                        return false;
                }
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

void list_midi([[maybe_unused]] const Options& o)
{
#ifdef GRAFITED_COREMIDI
    if (o.backend == "coreaudio") {
        const auto sources = backend::coremidi::sources();
        for (std::size_t i = 0; i < sources.size(); ++i) {
            std::cout << i << ": " << sources[i].name;
            if (sources[i].unique_id)
                std::cout << " uid=" << *sources[i].unique_id;
            std::cout << '\n';
        }
        return;
    }
#endif
#ifdef GRAFITED_ALSA
    if (o.backend == "alsa") {
        const auto sources = backend::alsa::midi_sources();
        for (std::size_t i = 0; i < sources.size(); ++i)
            std::cout << i << ": " << sources[i].name << '\n';
        return;
    }
#endif
    throw std::invalid_argument("MIDI enumeration unavailable");
}

}  // namespace grafite::app::synth
