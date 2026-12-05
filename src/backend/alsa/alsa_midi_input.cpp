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

#include "grafite/backend/alsa/alsa_midi_input.hpp"

#include <alsa/asoundlib.h>
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <poll.h>
#include <stdexcept>
#include <thread>

#include "alsa_midi_message.hpp"

namespace grafite::backend::alsa {
namespace {

void check(int result, const char* operation)
{
    if (result < 0) {
        throw std::runtime_error(std::string(operation) + ": " +
                                 snd_strerror(result));
    }
}

struct Seq {
    snd_seq_t* handle = nullptr;
    Seq() { check(snd_seq_open(&handle, "default", SND_SEQ_OPEN_DUPLEX,
                              SND_SEQ_NONBLOCK), "snd_seq_open"); }
    ~Seq() { if (handle) snd_seq_close(handle); }
    Seq(const Seq&) = delete;
    Seq& operator=(const Seq&) = delete;
};

bool readable(unsigned caps)
{
    constexpr auto required = SND_SEQ_PORT_CAP_READ |
                              SND_SEQ_PORT_CAP_SUBS_READ;
    return (caps & required) == required;
}

}  // namespace

std::vector<MidiSource> midi_sources()
{
    Seq seq;
    std::vector<MidiSource> result;
    snd_seq_client_info_t* client;
    snd_seq_port_info_t* port;
    snd_seq_client_info_alloca(&client);
    snd_seq_port_info_alloca(&port);
    snd_seq_client_info_set_client(client, -1);
    while (snd_seq_query_next_client(seq.handle, client) >= 0) {
        const int id = snd_seq_client_info_get_client(client);
        if (id == SND_SEQ_CLIENT_SYSTEM ||
            id == snd_seq_client_id(seq.handle)) continue;
        snd_seq_port_info_set_client(port, id);
        snd_seq_port_info_set_port(port, -1);
        while (snd_seq_query_next_port(seq.handle, port) >= 0) {
            if (!readable(snd_seq_port_info_get_capability(port))) continue;
            result.push_back({{id, snd_seq_port_info_get_port(port)},
                std::string(snd_seq_client_info_get_name(client)) + " / " +
                snd_seq_port_info_get_name(port)});
        }
    }
    return result;
}

struct AlsaMidiInput::Impl {
    Impl(MidiAddress address, io::TimedMidiInput& target)
        : source(address), input(target) {}

    ~Impl() { stop(); }

    void start()
    {
        if (source.client < 0 || source.client > 255 ||
            source.port < 0 || source.port > 255)
            throw std::invalid_argument("Invalid ALSA MIDI source address");
        check(snd_seq_set_client_name(seq.handle, "GRAFITE"),
              "snd_seq_set_client_name");
        port = snd_seq_create_simple_port(seq.handle, "GRAFITE MIDI input",
            SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE,
            SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION);
        check(port, "snd_seq_create_simple_port");
        check(snd_seq_connect_from(seq.handle, port, source.client,
                                  source.port), "snd_seq_connect_from");
        connected = true;
        const int count = snd_seq_poll_descriptors_count(seq.handle, POLLIN);
        check(count, "snd_seq_poll_descriptors_count");
        if (!count) throw std::runtime_error("No ALSA MIDI poll descriptor");
        descriptors.resize(static_cast<std::size_t>(count));
        const int filled = snd_seq_poll_descriptors(seq.handle,
            descriptors.data(), descriptors.size(), POLLIN);
        check(filled, "snd_seq_poll_descriptors");
        if (!filled) throw std::runtime_error("No ALSA MIDI poll descriptor");
        descriptors.resize(static_cast<std::size_t>(filled));
        worker = std::thread([this] { run(); });
    }

    void receive(const snd_seq_event_t& event) noexcept
    {
        ++stats.received;
        if (event.source.client != source.client ||
            event.source.port != source.port) {
            ++stats.foreign;
            return;
        }
        const auto arrival = io::monotonic_now();
        detail::ShortMessage message;
        switch (detail::decode(event, message)) {
        case detail::DecodeResult::invalid: ++stats.invalid; return;
        case detail::DecodeResult::unsupported: ++stats.unsupported; return;
        case detail::DecodeResult::message: break;
        }
        ++stats.arrival_timestamps;
        FrameIndex adjustment = 0;
        const auto result = input.submit_arrival(
            arrival, message.view(), adjustment);
        if (result != io::MidiSubmitResult::accepted) {
            stats.last_rejected_status = message.bytes[0];
            stats.last_rejected_data1 = message.size > 1
                ? message.bytes[1] : -1;
            stats.last_rejected_data2 = message.size > 2
                ? message.bytes[2] : -1;
        }
        switch (result) {
        case io::MidiSubmitResult::accepted:
            ++stats.accepted;
            if (adjustment) {
                ++stats.timing_adjustments;
                stats.max_adjustment_frames = std::max(
                    stats.max_adjustment_frames, adjustment);
            }
            break;
        case io::MidiSubmitResult::invalid_message: ++stats.invalid; break;
        case io::MidiSubmitResult::clock_unavailable:
            ++stats.clock_unavailable; break;
        case io::MidiSubmitResult::timestamp_out_of_range:
            ++stats.time_range; break;
        case io::MidiSubmitResult::full: ++stats.full; break;
        case io::MidiSubmitResult::out_of_order: ++stats.out_of_order; break;
        }
    }

    void run() noexcept
    {
        while (!stopping.load(std::memory_order_acquire)) {
            // Drain library-buffered events before polling the kernel.
            snd_seq_event_t* event = nullptr;
            const int rc = snd_seq_event_input(seq.handle, &event);
            if (rc >= 0 && event) {
                receive(*event);
                snd_seq_free_event(event);
                continue;
            }
            if (rc == -ENOSPC) { ++stats.overruns; continue; }
            if (rc == -EINTR) continue;
            if (rc != -EAGAIN) {
                stats.error = rc < 0 ? rc : -EIO;
                break;
            }
            const int ready = poll(descriptors.data(), descriptors.size(), 20);
            if (ready < 0) {
                if (errno == EINTR) continue;
                stats.error = -errno;
                break;
            }
            if (ready > 0) {
                unsigned short events = 0;
                const int result = snd_seq_poll_descriptors_revents(seq.handle,
                    descriptors.data(), descriptors.size(), &events);
                if (result < 0 || (events & (POLLERR | POLLHUP | POLLNVAL))) {
                    stats.error = result < 0 ? result : -EIO;
                    break;
                }
            }
        }
    }

    void stop() noexcept
    {
        stopping.store(true, std::memory_order_release);
        if (worker.joinable()) worker.join();
        if (connected) {
            stats.cleanup_errors += snd_seq_disconnect_from(seq.handle, port,
                source.client, source.port) < 0;
            connected = false;
        }
        if (port >= 0) {
            stats.cleanup_errors += snd_seq_delete_simple_port(seq.handle,
                                                               port) < 0;
            port = -1;
        }
        if (seq.handle) {
            stats.cleanup_errors += snd_seq_close(seq.handle) < 0;
            seq.handle = nullptr;
        }
    }

    MidiAddress source;
    io::TimedMidiInput& input;
    Seq seq;
    int port = -1;
    bool connected = false;
    std::vector<pollfd> descriptors;
    std::atomic<bool> stopping{false};
    std::thread worker;
    MidiInputStats stats;
};

AlsaMidiInput::AlsaMidiInput(MidiAddress address, io::TimedMidiInput& input)
    : impl_(std::make_unique<Impl>(address, input))
{
    impl_->start();
}
AlsaMidiInput::~AlsaMidiInput() = default;
void AlsaMidiInput::stop() noexcept { impl_->stop(); }
MidiInputStats AlsaMidiInput::stats() const noexcept { return impl_->stats; }

}  // namespace grafite::backend::alsa
