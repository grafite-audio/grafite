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

#include "grafite/backend/coremidi/coremidi_input.hpp"

#include <CoreMIDI/CoreMIDI.h>
#include <mach/mach_time.h>

#include <atomic>
#include <stdexcept>
#include <thread>

namespace grafite::backend::coremidi {

namespace {

std::string source_name(MIDIEndpointRef endpoint)
{
    CFStringRef name = nullptr;
    if (MIDIObjectGetStringProperty(endpoint, kMIDIPropertyDisplayName,
                                    &name) != noErr || !name) {
        return "Unknown MIDI source";
    }
    // Own the returned CFString even if allocating the C++ string fails.
    struct Release {
        CFStringRef value;
        ~Release() { CFRelease(value); }
    } release{name};
    const auto size = CFStringGetMaximumSizeForEncoding(
        CFStringGetLength(name), kCFStringEncodingUTF8);
    if (size < 0) {
        return "Unknown MIDI source";
    }
    std::string result(static_cast<std::size_t>(size) + 1, '\0');
    if (!CFStringGetCString(name, result.data(), size + 1,
                            kCFStringEncodingUTF8)) {
        return "Unknown MIDI source";
    }
    result.resize(std::char_traits<char>::length(result.c_str()));
    return result;
}

void check(OSStatus status, const char* operation)
{
    if (status != noErr) {
        throw std::runtime_error(std::string(operation) + ": " +
                                 std::to_string(status));
    }
}

struct CallbackState {
    explicit CallbackState(io::TimedMidiInput& input) : decoder(input)
    {
        if (mach_timebase_info(&timebase) != KERN_SUCCESS ||
            !timebase.numer || !timebase.denom) {
            throw std::runtime_error("Cannot read Mach timebase");
        }
    }

    void receive(const MIDIPacketList* list) noexcept
    {
        const auto admission = gate.enter();
        if (admission == io::MidiCallbackGate::Admission::closed) {
            closed_callbacks.fetch_add(1, std::memory_order_relaxed);
            closed_packets.fetch_add(list->numPackets, std::memory_order_relaxed);
            return;
        }
        if (admission == io::MidiCallbackGate::Admission::busy) {
            busy_callbacks.fetch_add(1, std::memory_order_relaxed);
            busy_packets.fetch_add(list->numPackets, std::memory_order_relaxed);
            return;
        }
        struct Leave {
            io::MidiCallbackGate& gate;
            ~Leave() { gate.leave(); }
        } leave{gate};

        ++callbacks;
        // Pair the Mach clock with the process steady-clock epoch rather
        // than assuming identical epochs or treating ticks as nanoseconds.
        const auto before = mach_absolute_time();
        const auto arrival = io::monotonic_now();
        const auto after = mach_absolute_time();
        const auto reference = before + (after - before) / 2;
        const MIDIPacket* packet = &list->packet[0];
        for (UInt32 i = 0; i < list->numPackets; ++i) {
            const auto time = io::map_midi_packet_time(
                packet->timeStamp, reference, arrival,
                timebase.numer, timebase.denom);
            decoder.receive(time, {packet->data, packet->length});
            if (i + 1 < list->numPackets) {
                packet = MIDIPacketNext(packet);
            }
        }
    }

    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    io::MidiCallbackGate gate;
    io::MidiPacketInput decoder;
    mach_timebase_info_data_t timebase{};
    std::uint64_t callbacks = 0;
    std::atomic<std::uint64_t> busy_callbacks{0};
    std::atomic<std::uint64_t> busy_packets{0};
    std::atomic<std::uint64_t> closed_callbacks{0};
    std::atomic<std::uint64_t> closed_packets{0};
};

}  // namespace

std::vector<MidiSource> sources()
{
    std::vector<MidiSource> result;
    const auto count = MIDIGetNumberOfSources();
    for (ItemCount i = 0; i < count; ++i) {
        const auto endpoint = MIDIGetSource(i);
        if (endpoint) {
            SInt32 uid = 0;
            const bool known = MIDIObjectGetIntegerProperty(
                endpoint, kMIDIPropertyUniqueID, &uid) == noErr && uid != 0;
            result.push_back({endpoint, source_name(endpoint),
                known ? std::optional<std::int32_t>(uid) : std::nullopt});
        }
    }
    return result;
}

struct CoreMidiInput::Impl {
    explicit Impl(io::TimedMidiInput& input)
        : state(std::make_shared<CallbackState>(input)) {}

    ~Impl() { stop(); }

    void stop() noexcept
    {
        state->gate.close();
        // Wait only on the control side. After close, no new callback
        // can access borrowed input; wait for the already admitted one.
        while (state->gate.active()) {
            std::this_thread::yield();
        }
        if (connected) {
            cleanup_errors += MIDIPortDisconnectSource(port, endpoint) != noErr;
            connected = false;
        }
        if (port) {
            cleanup_errors += MIDIPortDispose(port) != noErr;
            port = 0;
        }
        if (client) {
            cleanup_errors += MIDIClientDispose(client) != noErr;
            client = 0;
        }
    }

    std::shared_ptr<CallbackState> state;
    MIDIClientRef client = 0;
    MIDIPortRef port = 0;
    MIDIEndpointRef endpoint = 0;
    bool connected = false;
    std::uint32_t cleanup_errors = 0;
};

CoreMidiInput::CoreMidiInput(std::uint32_t endpoint, io::TimedMidiInput& input)
    : impl_(std::make_unique<Impl>(input))
{
    if (!endpoint) {
        throw std::invalid_argument("Invalid CoreMIDI source");
    }
    impl_->endpoint = endpoint;
    check(MIDIClientCreate(CFSTR("GRAFITE"), nullptr, nullptr,
                           &impl_->client), "MIDIClientCreate");
    // Legacy MIDI 1.0 packet API by design. The copied block owns its
    // state, never the backend object or the borrowed queue. A late
    // callback after shutdown only sees the permanently closed gate.
    const auto state = impl_->state;
    check(MIDIInputPortCreateWithBlock(
        impl_->client, CFSTR("GRAFITE MIDI input"), &impl_->port,
        ^(const MIDIPacketList* list, void*) {
            state->receive(list);
        }), "MIDIInputPortCreateWithBlock");
    check(MIDIPortConnectSource(impl_->port, endpoint, nullptr),
          "MIDIPortConnectSource");
    impl_->connected = true;
}

CoreMidiInput::~CoreMidiInput() = default;

void CoreMidiInput::stop() noexcept { impl_->stop(); }

InputStats CoreMidiInput::stats() const noexcept
{
    const auto& state = *impl_->state;
    return {state.decoder.stats(), state.callbacks,
            state.busy_callbacks.load(std::memory_order_relaxed),
            state.busy_packets.load(std::memory_order_relaxed),
            impl_->cleanup_errors,
            state.closed_callbacks.load(std::memory_order_relaxed),
            state.closed_packets.load(std::memory_order_relaxed)};
}

}  // namespace grafite::backend::coremidi
