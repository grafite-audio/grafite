// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "processing_probe.hpp"
#include "../../apps/grafited/signal_capture.hpp"
#include "../../apps/grafited/native_input.hpp"
#include "grafite/io/output_channel_router.hpp"
#include "grafite/io/silent_input_processor.hpp"
#include "grafite/dsp/signal_clamp.hpp"
#include "grafite/control/parameter_bank.hpp"
#include "grafite/session/builtin_catalog.hpp"
#include "grafite/session/session_file.hpp"

#include <cstddef>
#include <limits>
#include <cstdlib>
#include <new>

namespace {
struct Counts {
    std::size_t allocations = 0;
    std::size_t deallocations = 0;
};
thread_local bool tracking = false;
thread_local Counts counts;

class Scope {
public:
    Scope() noexcept { counts = {}; tracking = true; }
    ~Scope() { tracking = false; }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
};

void* allocate(std::size_t n, std::size_t alignment = 0)
{
    if (tracking) ++counts.allocations;
    void* ptr = nullptr;
    if (alignment) {
        if (posix_memalign(&ptr, alignment, n ? n : 1) != 0) ptr = nullptr;
    } else {
        ptr = std::malloc(n ? n : 1);
    }
    if (!ptr) throw std::bad_alloc();
    return ptr;
}

void release(void* ptr) noexcept
{
    if (tracking && ptr) ++counts.deallocations;
    std::free(ptr);
}
} // namespace

// Test executable only: intercept replaceable C++ allocation functions,
// not direct malloc/free, custom allocators or other threads.
void* operator new(std::size_t n) { return allocate(n); }
void* operator new[](std::size_t n) { return allocate(n); }
void* operator new(std::size_t n, std::align_val_t a)
{ return allocate(n, static_cast<std::size_t>(a)); }
void* operator new[](std::size_t n, std::align_val_t a)
{ return allocate(n, static_cast<std::size_t>(a)); }
void* operator new(std::size_t n, const std::nothrow_t&) noexcept
{ try { return ::operator new(n); } catch (...) { return nullptr; } }
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept
{ try { return ::operator new[](n); } catch (...) { return nullptr; } }
void* operator new(std::size_t n, std::align_val_t a,
                   const std::nothrow_t&) noexcept
{ try { return ::operator new(n, a); } catch (...) { return nullptr; } }
void* operator new[](std::size_t n, std::align_val_t a,
                     const std::nothrow_t&) noexcept
{ try { return ::operator new[](n, a); } catch (...) { return nullptr; } }

void operator delete(void* p) noexcept { release(p); }
void operator delete[](void* p) noexcept { release(p); }
void operator delete(void* p, std::size_t) noexcept { release(p); }
void operator delete[](void* p, std::size_t) noexcept { release(p); }
void operator delete(void* p, std::align_val_t) noexcept { release(p); }
void operator delete[](void* p, std::align_val_t) noexcept { release(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept
{ release(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept
{ release(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { release(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { release(p); }
void operator delete(void* p, std::align_val_t, const std::nothrow_t&) noexcept
{ release(p); }
void operator delete[](void* p, std::align_val_t, const std::nothrow_t&) noexcept
{ release(p); }

int main()
{
    // Direct calls (not a potentially elided new expression) validate
    // the interceptor in the same build configuration as the probe.
    {
        Scope scope;
        auto* p = ::operator new(8);
        ::operator delete(p);
        auto* q = ::operator new[](32, std::align_val_t{64});
        ::operator delete[](q, std::align_val_t{64});
    }
    GRAFITE_CHECK(counts.allocations == 2 && counts.deallocations == 2);

    auto measured = [](auto&& process) {
        {
            Scope scope;
            process();
        }
        GRAFITE_CHECK_MSG(counts.allocations == 0,
                          "C++ allocation during processing");
        GRAFITE_CHECK_MSG(counts.deallocations == 0,
                          "C++ deallocation during processing");
    };
    grafite::test::exercise_processing(measured);

    using namespace grafite;
    ParameterBank discrete({{{1}, "mode", "Mode", "", 0, 5, 0,
                             {{0, "off"}, {5, "on"}}}});
    const auto valid = event::ParameterEvent::make(0, {1}, 5);
    const auto invalid = event::ParameterEvent::make(0, {1}, 2.5);
    auto result = ParameterUpdate::not_parameter;
    measured([&] { result = discrete.apply(valid); });
    GRAFITE_CHECK(result == ParameterUpdate::applied && discrete.value(0) == 5);
    measured([&] { result = discrete.apply(invalid); });
    GRAFITE_CHECK(result == ParameterUpdate::out_of_range && discrete.value(0) == 5);
    measured([&] { discrete.reset(); });
    GRAFITE_CHECK(discrete.value(0) == 0);

    grafite::test::GainFixture fixture(0.5);
    ExecutionDomain domain(std::move(fixture.graph).compile(grafite::test::probe_spec));
    runtime::RuntimeHost host(std::move(domain),
        {{{1}, fixture.input}}, {{{1}, fixture.output}});
    daemon::SignalCapture capture(host, host.processor(), {1}, 80);
    AudioBuffer input(1, 64), output(1, 64);
    std::array<ConstAudioBufferView, 1> in{input.view()};
    std::array<AudioBufferView, 1> out{output.view()};
    for (FrameCount n : {64, 17, 0, 32})
        measured([&] { capture.process(in, out, n); });
    GRAFITE_CHECK(capture.captured_frames() == 80 && capture.invalid_blocks() == 0);

    io::OutputChannelRouter router(host.processor(), 1, 64,
                                   io::ChannelRouting({0, 0}));
    AudioBuffer stereo(2, 64);
    std::array<AudioBufferView, 1> stereo_out{stereo.view()};
    for (FrameCount n : {64, 17, 0, 32})
        measured([&] { router.process(in, stereo_out, n); });
    GRAFITE_CHECK(router.invalid_blocks() == 0);
    const std::array<ChannelCount, 1> widths{1};
    io::SilentInputProcessor silent(router, widths, 64);
    for (FrameCount n : {64, 17, 0, 32})
        measured([&] { silent.process({}, stereo_out, n); });
    GRAFITE_CHECK(silent.invalid_blocks() == 0);
    daemon::NativeInputBridge bridge(router, grafite::test::probe_spec);
    AudioBuffer capture_input(1, bridge.buffer_spec().target);
    measured([&] { bridge.sink().process_input(capture_input.view(),
                                               capture_input.frames()); });
    for (FrameCount n : {64, 17, 0, 32}) {
        measured([&] { bridge.sink().process_input(input.view(), n); });
        measured([&] { bridge.process({}, stereo_out, n); });
    }
    GRAFITE_CHECK(bridge.diagnostics().healthy());


    Graph clamp;
    const auto clamp_in = clamp.add_audio_input("in", 2);
    const auto clamp_out = clamp.add_audio_output("out", 2);
    auto& node = clamp.add_node<dsp::SignalClampNode>(2);
    clamp.connect(clamp_in, node, AudioInputIndex{0});
    clamp.connect(node, AudioOutputIndex{0}, clamp_out);
    Engine clamp_engine(std::move(clamp).compile(grafite::test::probe_spec));
    auto samples = clamp_engine.audio_input_buffer(clamp_in);
    samples(0, 0) = 100;
    samples(0, 1) = -100;
    samples(0, 2) = std::numeric_limits<Sample>::quiet_NaN();
    samples(1, 0) = -0.5;
    samples(1, 1) = std::numeric_limits<Sample>::infinity();
    samples(1, 2) = 0.25;
    for (FrameCount n : {64, 17, 0, 32})
        measured([&] { clamp_engine.process(n); });
    const auto clamped = clamp_engine.audio_output_buffer(clamp_out);
    GRAFITE_CHECK(clamped(0, 0) == 1 && clamped(0, 1) == -1 && clamped(0, 2) == 0);
    GRAFITE_CHECK(clamped(1, 0) == -0.5 && clamped(1, 1) == 0 &&
                  clamped(1, 2) == 0.25);

    // Exercise the actual shipped instrument, including the delayed
    // self-route and scheduled gain/enable changes; setup is unmeasured.
    namespace sess = grafite::session;
    sess::ModuleCatalog catalog;
    sess::register_builtin_provider(catalog);
    const auto definition = sess::load_session(
        "examples/instruments/subtractive/subtractive.session.json",
        catalog.registry());
    const sess::SessionBuilder builder(catalog.registry(), catalog.contracts());
    auto instrument = builder.build(definition);
    const auto set = [&](const char* input_id, const char* key,
                         FrameCount frame, double value) {
        const auto id = instrument.resolved.parameter({"voice", input_id, key}).id;
        GRAFITE_CHECK(instrument.runtime.event_queues.at(
            std::string(input_id) + "_control")->submit(
                frame, event::ParameterEvent::make(0, id, value)) ==
                event::SubmitResult::accepted);
    };
    set("feedback_level", "gain", 37, 4);
    set("enable_feedback", "enabled", 19, 1);
    set("enable_feedback", "enabled", 1537, 0);
    auto& notes = *instrument.runtime.event_queues.at("keyboard");
    GRAFITE_CHECK(notes.submit(0, event::MidiEvent::make(0, 0x90, 69, 100)) ==
                  event::SubmitResult::accepted);
    GRAFITE_CHECK(notes.submit(2001, event::MidiEvent::make(0, 0xb0, 120, 0)) ==
                  event::SubmitResult::accepted);
    auto& instrument_host = *instrument.runtime.host;
    AudioBuffer instrument_in(1, 512), instrument_out(1, 512);
    const std::array<ConstAudioBufferView, 1> instrument_inputs{instrument_in.view()};
    std::array<AudioBufferView, 1> instrument_outputs{instrument_out.view()};
    for (FrameCount n : {512, 127, 512, 1, 512, 512, 17})
        measured([&] { instrument_host.processor().process(
            instrument_inputs, instrument_outputs, n); });
    GRAFITE_CHECK(instrument_host.stopped_frame_position() == 2193);
    GRAFITE_CHECK(notes.stats().delivered == 2);
    GRAFITE_CHECK(instrument.runtime.event_queues.at("enable_feedback_control")
                  ->stats().delivered == 2);
    measured([&] { instrument_host.reset(); });
    measured([&] { instrument_host.processor().process(
        instrument_inputs, instrument_outputs, 512); });
    GRAFITE_CHECK(instrument_out(0, 0) == 0);

    // Exercise the real 8+2 voice recipe with dense assignment, shared
    // parameter replay, reserve exhaustion, CC120 and stopped reset.
    const auto poly = sess::load_session(
        "examples/instruments/subtractive/subtractive_poly.session.json",
        catalog.registry());
    auto pool = builder.build(poly);
    auto& midi = *pool.runtime.event_queues.at("keyboard");
    auto& parameters = *pool.runtime.event_queues.at("parameter_control");
    for (unsigned i = 0; i < 13; ++i)
        GRAFITE_CHECK(midi.submit(21 + i * 19,
            event::MidiEvent::make(0, 0x90, 48 + i, 100)) ==
            event::SubmitResult::accepted);
    const auto gain = pool.resolved.parameter({"voice", "parameters", "level1.gain"}).id;
    GRAFITE_CHECK(parameters.submit(173, event::ParameterEvent::make(0, gain, 0.3)) ==
        event::SubmitResult::accepted);
    GRAFITE_CHECK(midi.submit(622, event::MidiEvent::make(0, 0xb0, 64, 127)) ==
        event::SubmitResult::accepted);
    GRAFITE_CHECK(midi.submit(700, event::MidiEvent::make(0, 0x80, 60, 0)) ==
        event::SubmitResult::accepted);
    GRAFITE_CHECK(midi.submit(900, event::MidiEvent::make(0, 0xb0, 64, 0)) ==
        event::SubmitResult::accepted);
    GRAFITE_CHECK(midi.submit(2001, event::MidiEvent::make(0, 0xb0, 120, 0)) ==
        event::SubmitResult::accepted);
    auto& pool_host = *pool.runtime.host;
    const std::array<ConstAudioBufferView, 0> no_inputs{};
    for (FrameCount n : {512, 127, 512, 1, 512, 512, 17})
        measured([&] { pool_host.processor().process(no_inputs, instrument_outputs, n); });
    GRAFITE_CHECK(midi.stats().delivered == 17 && parameters.stats().delivered == 1);
    GRAFITE_CHECK(pool_host.stopped_frame_position() == 2193);
    measured([&] { pool_host.reset(); });
    measured([&] { pool_host.processor().process(no_inputs, instrument_outputs, 512); });
    GRAFITE_CHECK(instrument_out(0, 0) == 0);
}
