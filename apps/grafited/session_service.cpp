// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#include "session_service.hpp"
#ifdef GRAFITED_CORDA
#include <grafite/corda/session.hpp>
#endif
#include "session_runtime.hpp"
#include "session_control.hpp"
#include "session_emergency.hpp"
#include "session_applied_state.hpp"
#include "native_midi_sources.hpp"
#include "native_input.hpp"
#include "session_null_driver.hpp"
#include "signal_capture.hpp"
#include "../common/audio_meter.hpp"
#include "../common/service/lifecycle.hpp"
#include "../common/service/output_mute.hpp"
#include "grafite/io/output_protection_processor.hpp"
#include "grafite/io/output_channel_router.hpp"
#include "grafite/io/silent_input_processor.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <functional>
#include <iostream>
#include <memory>
#include <thread>

#ifdef GRAFITED_LOCAL_HTTP
#include "../common/service/local_http.hpp"
#include "../common/service/json.hpp"
#include "session_v2.hpp"
#endif
#ifdef GRAFITED_COREAUDIO
#include "grafite/backend/coreaudio/coreaudio_input_backend.hpp"
#include "grafite/backend/coreaudio/coreaudio_output_backend.hpp"
#endif
#ifdef GRAFITED_ALSA
#include "grafite/backend/alsa/alsa_capture.hpp"
#include "grafite/backend/alsa/alsa_playback.hpp"
#endif

namespace grafite::daemon {
namespace {
using namespace grafite::app::service;

#ifdef GRAFITED_LOCAL_HTTP
// The generic daemon has exactly one wire adapter. Standalone synth
// routing is independent and continues to use its own v1 contract.
HttpResponse request(std::string_view backend, SessionControl& control,
                     const LocalHttp& http,
                     std::string_view method, std::string_view target,
                     std::string_view body, bool& shutdown)
{
    if (shutdown) return http_error(503, "shutting_down");
    if (!target.starts_with("/v2/")) return http_error(404, "unknown_endpoint");
    const auto& s = http.stats();
    const v2::ServiceDiagnostics diagnostics{backend, s.accept_errors,
        s.resource_backoffs, s.configure_errors, s.idle_evictions,
        s.header_timeouts, s.response_timeouts};
    return v2::request(control, method, target, body, diagnostics, shutdown);
}

#endif

#if defined(GRAFITED_COREAUDIO) || defined(GRAFITED_ALSA)
void report_input_binding(const std::string& bus, const NativeInputBridge& bridge)
{
    const auto buffer = bridge.buffer_spec();
    std::cout << "native_input_mode=capture native_input_bus=" << bus
              << " input_fifo_target=" << buffer.target
              << " input_fifo_capacity=" << buffer.capacity << std::endl;
}

void report_input_bridge(const NativeInputBridge::Diagnostics& b)
{
    std::cout << " capture_received_frames=" << b.capture.received_frames
              << " capture_written_frames=" << b.capture.written_frames
              << " capture_dropped_frames=" << b.capture.dropped_frames
              << " capture_overflow_events=" << b.capture.overflow_events
              << " capture_invalid_blocks=" << b.capture.invalid_blocks
              << " input_invalid_blocks=" << b.invalid_blocks
              << " input_underflow_events=" << b.underflow_events
              << " input_underflow_frames=" << b.underflow_frames
              << " input_recovery_events=" << b.recovery_events
              << " input_fifo_pending=" << b.pending_frames
              << " input_fifo_peak=" << b.peak_occupancy
              << " input_drift_ppm=" << b.drift_ppm << '\n';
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
    healthy = healthy && !events.dropped && !emergency.recoveries();
    if (emergency.recoveries())
        std::cout << "midi_recoveries=" << emergency.recoveries() << '\n';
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
    std::function<void(session::ModuleCatalog&)> extend;
#ifdef GRAFITED_CORDA
    if (!o.corda_banks.empty()) {
        extend = [&o](session::ModuleCatalog& catalog) {
            std::vector<std::filesystem::path> paths;
            for (const auto& bank : o.corda_banks) {
                if (o.save_session_file && std::filesystem::exists(*o.save_session_file) &&
                    std::filesystem::equivalent(*o.save_session_file, bank))
                    throw std::invalid_argument("Cannot save a session over a Corda bank");
                paths.emplace_back(bank);
            }
            (void)corda::register_provider(catalog, paths);
        };
    }
#endif
    SessionRuntime s(*o.session_file, std::move(exclusive), std::move(merged),
                     std::move(extend));
    const auto* selected = inventory ? &*inventory : nullptr;
    const auto spec = s.definition.processing;
    if (o.audio_input)
        validate_native_input_binding(*o.audio_input, s.definition.audio_inputs, s.inputs);
    SessionEmergency emergency(s);
#ifdef GRAFITED_CORDA
    if (!o.corda_banks.empty()) emergency.monitor_ingress(s, "corda.instrument");
#endif
    SessionAppliedState applied(s, emergency,
        static_cast<FrameCount>(std::ceil(0.05 * spec.sample_rate)));
    std::unique_ptr<SignalCapture> capture;
    if (o.capture_dir)
        capture = std::make_unique<SignalCapture>(
            s.host(), applied, s.outputs, *o.capture_frames);
    app::Meter meter(capture ? static_cast<io::AudioProcessor&>(*capture) : applied);
    io::OutputProtectionProcessor protection(meter, o.protect_output);
    OutputMute mute(protection, spec.max_block_size,
        static_cast<FrameCount>(std::ceil(0.005 * spec.sample_rate)),
        s.inputs, s.outputs);
    if (o.backend == "null") {
        return run(o, s, meter, protection, mute, emergency, applied, selected,
            std::make_unique<SessionNullDriver>(mute, s.inputs, s.outputs, spec),
            [](const auto&) { return false; }, [&](const auto&) {
                if (!capture) return true;
                std::vector<std::string> ids;
                for (const auto& bus : s.definition.audio_outputs)
                    ids.push_back(bus.identity.id);
                capture->write(*o.capture_dir, ids);
                return capture->invalid_blocks() == 0;
            }
#ifdef GRAFITED_LOCAL_HTTP
            , listener
#endif
            );
    }
    auto mapping = native_output_mapping(s.outputs, o.output_map);
    std::unique_ptr<io::OutputChannelRouter> router;
    if (mapping)
        router = std::make_unique<io::OutputChannelRouter>(
            mute, s.outputs[0], spec.max_block_size, std::move(*mapping));
    io::AudioProcessor& mapped = router ?
        static_cast<io::AudioProcessor&>(*router) : mute;
    std::unique_ptr<io::SilentInputProcessor> silent;
    if (!s.inputs.empty() && !o.audio_input) {
        silent = std::make_unique<io::SilentInputProcessor>(
            mapped, s.inputs, spec.max_block_size);
        std::cout << "native_input_mode=silence" << std::endl;
    }
    [[maybe_unused]] io::AudioProcessor& playback = silent ?
        static_cast<io::AudioProcessor&>(*silent) : mapped;
    [[maybe_unused]] const auto mapping_healthy = [&] {
        const auto invalid = router ? router->invalid_blocks() : 0;
        const auto invalid_input = silent ? silent->invalid_blocks() : 0;
        if (router)
            std::cout << "output_mapping_invalid_blocks=" << invalid << '\n';
        if (silent)
            std::cout << "silent_input_invalid_blocks=" << invalid_input << '\n';
        return invalid == 0 && invalid_input == 0;
    };
    if (o.output_map)
        std::cout << "native_output_map=" << (*o.output_map)[0] << ','
                  << (*o.output_map)[1] << " logical_channels=" << s.outputs[0]
                  << " native_channels=2" << std::endl;
#ifdef GRAFITED_COREAUDIO
    if (o.backend == "coreaudio") {
        if (o.audio_input) {
            NativeInputBridge bridge(mapped, spec);
            using Capture = io::CoreAudioInputBackend;
            using Playback = io::CoreAudioOutputBackend;
            using Driver = CapturePlaybackDriver<Capture, Playback>;
            auto input = std::make_unique<Capture>(bridge.sink(),
                spec.sample_rate, spec.max_block_size);
            auto output = std::make_unique<Playback>(bridge,
                spec.sample_rate, spec.max_block_size);
            auto driver = std::make_unique<Driver>(std::move(input), std::move(output));
            report_input_binding(*o.audio_input, bridge);
            CaptureProgress progress;
            return run(o, s, meter, protection, mute, emergency, applied, selected,
                std::move(driver), [&](const auto& d) {
                    const auto stats = d.capture().diagnostics();
                    return stats.render_errors ||
                        progress.stalled(stats.frames, CaptureProgress::Clock::now());
                }, [&](const auto& d) {
                    const auto a = d.capture().diagnostics();
                    const auto b = bridge.diagnostics();
                    std::cout << "capture_callbacks=" << a.callbacks
                              << " capture_frames=" << a.frames
                              << " capture_render_errors=" << a.render_errors
                              << " capture_last_render_status=" << d.capture().last_render_status()
                              << " capture_maximum_gap_ns=" << a.maximum_callback_gap_ns;
                    report_input_bridge(b);
                    const bool mapping_ok = mapping_healthy();
                    return mapping_ok && b.healthy() && a.frames && !a.render_errors &&
                        a.frames == b.capture.received_frames && !d.playback().diagnostics().invalid_output_callbacks;
                }
#ifdef GRAFITED_LOCAL_HTTP
                , listener
#endif
                );
        }
        return run(o, s, meter, protection, mute, emergency, applied, selected,
            std::make_unique<io::CoreAudioOutputBackend>(playback,
                spec.sample_rate, spec.max_block_size),
            [](const auto&) { return false; },
            [&](const auto& d) {
                return mapping_healthy() && !d.diagnostics().invalid_output_callbacks;
            }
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
        if (o.audio_input) {
            NativeInputBridge bridge(mapped, spec);
            using Capture = io::alsa::AlsaCapture;
            using Playback = io::alsa::AlsaPlayback;
            using Driver = CapturePlaybackDriver<Capture, Playback>;
            auto input_config = config;
            input_config.device = o.input_pcm.value_or("default");
            input_config.direction = io::alsa::Direction::capture;
            input_config.channels = 1;
            auto input = std::make_unique<Capture>(input_config, bridge.sink(),
                spec.max_block_size, std::nullopt);
            auto output = std::make_unique<Playback>(config, bridge,
                spec.max_block_size, std::nullopt);
            std::cout << "alsa_capture_period=" << input->config().period_frames
                      << " alsa_capture_buffer=" << input->config().buffer_frames
                      << " alsa_playback_period=" << output->config().period_frames
                      << " alsa_playback_buffer=" << output->config().buffer_frames
                      << std::endl;
            auto driver = std::make_unique<Driver>(std::move(input), std::move(output));
            report_input_binding(*o.audio_input, bridge);
            CaptureProgress progress;
            return run(o, s, meter, protection, mute, emergency, applied, selected,
                std::move(driver), [&](const auto& d) {
                    return d.capture().transfer_finished() ||
                        d.playback().transfer_finished() ||
                        progress.stalled(d.capture().delivered_frames(),
                                         CaptureProgress::Clock::now());
                }, [&](const auto& d) {
                    const auto a = d.capture().diagnostics();
                    const auto p = d.playback().diagnostics();
                    const auto b = bridge.diagnostics();
                    std::cout << "alsa_capture_frames=" << a.captured_frames
                              << " alsa_capture_delivered=" << a.delivered_frames
                              << " alsa_capture_reads=" << a.read_calls
                              << " alsa_capture_partial_reads=" << a.partial_reads
                              << " alsa_capture_wait_timeouts=" << a.wait_timeouts
                              << " alsa_capture_xruns=" << a.xruns
                              << " alsa_capture_recoveries=" << a.recoveries
                              << " alsa_capture_error=" << a.error
                              << " alsa_capture_cleanup_error=" << a.cleanup_error
                              << " alsa_capture_cancelled=" << a.cancelled
                              << '\n';
                    std::cout << "alsa_processed_frames=" << p.processed_frames
                              << " alsa_written_frames=" << p.written_frames
                              << " alsa_xruns=" << p.xruns
                              << " alsa_recoveries=" << p.recoveries
                              << " alsa_error=" << p.error
                              << " alsa_cleanup_error=" << p.cleanup_error
                              << " alsa_cancelled=" << p.cancelled;
                    report_input_bridge(b);
                    const bool mapping_ok = mapping_healthy();
                    // A recovered PCM XRUN in either direction can break
                    // continuity even when the FIFO reports no loss.
                    return mapping_ok && b.healthy() && a.continuous &&
                        a.cancelled && !a.error && !a.cleanup_error && !a.xruns &&
                        a.captured_frames == a.delivered_frames &&
                        a.delivered_frames == b.capture.received_frames &&
                        p.continuous && p.cancelled && !p.error &&
                        !p.cleanup_error && !p.xruns && p.written_frames > 0;
                }
#ifdef GRAFITED_LOCAL_HTTP
                , listener
#endif
                );
        }
        return run(o, s, meter, protection, mute, emergency, applied, selected,
            std::make_unique<io::alsa::AlsaPlayback>(config, playback,
                spec.max_block_size, std::nullopt),
            [](const auto& d) { return d.transfer_finished(); },
            [&](const auto& d) {
                const auto a = d.diagnostics();
                std::cout << "alsa_xruns=" << a.xruns << " alsa_error=" << a.error
                          << " alsa_cleanup_error=" << a.cleanup_error << '\n';
                return mapping_healthy() && !a.error && !a.cleanup_error;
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
