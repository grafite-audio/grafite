// =============================================================================
// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
// =============================================================================

#ifndef GRAFITED_NATIVE_MIDI_SOURCES_HPP
#define GRAFITED_NATIVE_MIDI_SOURCES_HPP

#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "grafite/io/timed_midi_input.hpp"
#include "../common/service/host_config.hpp"
#ifdef GRAFITED_COREMIDI
#include "grafite/backend/coremidi/coremidi_input.hpp"
#elif defined(GRAFITED_ALSA)
#include "grafite/backend/alsa/alsa_midi_input.hpp"
#endif

namespace grafite::daemon {

/// Startup-only native source owner. One driver per dedicated queue.
/// Construct after the audio clock is ready; destroy before the audio
/// session and borrowed adapters. No live rebinding or shared producer.
class NativeMidiSources {
public:
    using Bindings = std::map<std::string, unsigned>;
    using MergedBindings = std::multimap<std::string, unsigned>;
    using Adapters = std::map<unsigned, std::unique_ptr<io::TimedMidiInput>>;

#ifdef GRAFITED_COREMIDI
    using Inventory = std::vector<backend::coremidi::MidiSource>;
#elif defined(GRAFITED_ALSA)
    using Inventory = std::vector<backend::alsa::MidiSource>;
#else
    struct NoSource { std::string name; };
    using Inventory = std::vector<NoSource>;
#endif

    static Inventory enumerate()
    {
#ifdef GRAFITED_COREMIDI
        return backend::coremidi::sources();
#elif defined(GRAFITED_ALSA)
        return backend::alsa::midi_sources();
#else
        throw std::invalid_argument("Native MIDI not compiled");
#endif
    }

    static void list()
    {
        const auto sources = enumerate();
        for (std::size_t i = 0; i < sources.size(); ++i) {
            std::cout << i << ": " << sources[i].name;
#ifdef GRAFITED_COREMIDI
            if (sources[i].unique_id)
                std::cout << " uid=" << *sources[i].unique_id;
#endif
            std::cout << '\n';
        }
    }

    NativeMidiSources(const Bindings& exclusive, const MergedBindings& merged,
                      const Adapters& adapters,
                      const Inventory* inventory = nullptr)
    {
        std::vector<std::pair<std::string, unsigned>> bindings(exclusive.begin(),
                                                               exclusive.end());
        bindings.insert(bindings.end(), merged.begin(), merged.end());
        if (bindings.empty()) return;
#if defined(GRAFITED_COREMIDI) || defined(GRAFITED_ALSA)
        const auto local = inventory ? Inventory{} : enumerate();
        const auto& sources = inventory ? *inventory : local;
        for (const auto& [id, index] : bindings) {
            if (index >= sources.size())
                throw std::invalid_argument("Native MIDI source index unavailable: " + id);
            (void)adapters.at(index);
        }
        drivers_.reserve(bindings.size());
        for (const auto& [id, index] : bindings) {
#ifdef GRAFITED_COREMIDI
            auto driver = std::make_unique<Driver>(sources[index].endpoint,
                                                    *adapters.at(index));
#else
            auto driver = std::make_unique<Driver>(sources[index].address,
                                                    *adapters.at(index));
#endif
            drivers_.push_back({id, index, std::move(driver)});
            std::cout << "midi_queue=" << id << " source_index=" << index
                      << " source_name=" << sources[index].name << '\n';
        }
#else
        (void)adapters;
        (void)inventory;
        throw std::invalid_argument("Native MIDI not compiled");
#endif
    }

    NativeMidiSources(const NativeMidiSources&) = delete;
    NativeMidiSources& operator=(const NativeMidiSources&) = delete;

    /// Called only on the control owner. Drivers stop before stats are read.
    /// Input loss is reported and prevents a healthy saved session.
    bool stop()
    {
        bool healthy = true;
#if defined(GRAFITED_COREMIDI) || defined(GRAFITED_ALSA)
        for (auto& [id, index, driver] : drivers_) {
            driver->stop();
            const auto s = driver->stats();
#ifdef GRAFITED_COREMIDI
            const auto& p = s.packets;
            std::cout << "midi_queue=" << id << " source_index=" << index
                      << " accepted=" << p.accepted
                      << " full=" << p.full << " out_of_order=" << p.out_of_order
                      << " clock_unavailable=" << p.clock_unavailable
                      << " time_range=" << p.timestamp_out_of_range
                      << " invalid=" << p.invalid_message
                      << " malformed=" << p.malformed
                      << " busy_callbacks=" << s.busy_callbacks
                      << " timing_adjustments=" << p.timing_adjustments
                      << " max_adjustment_frames=" << p.max_adjustment_frames
                      << " cleanup_errors=" << s.cleanup_errors << '\n';
            healthy = healthy && !p.full && !p.out_of_order &&
                !p.clock_unavailable && !p.timestamp_out_of_range &&
                !s.busy_callbacks && !s.cleanup_errors;
#else
            std::cout << "midi_queue=" << id << " source_index=" << index
                      << " accepted=" << s.accepted
                      << " full=" << s.full << " out_of_order=" << s.out_of_order
                      << " clock_unavailable=" << s.clock_unavailable
                      << " time_range=" << s.time_range
                      << " invalid=" << s.invalid
                      << " unsupported=" << s.unsupported
                      << " overruns=" << s.overruns << " error=" << s.error
                      << " timing_adjustments=" << s.timing_adjustments
                      << " max_adjustment_frames=" << s.max_adjustment_frames
                      << " cleanup_errors=" << s.cleanup_errors << '\n';
            healthy = healthy && !s.full && !s.out_of_order &&
                !s.clock_unavailable && !s.time_range && !s.overruns &&
                !s.error && !s.cleanup_errors;
#endif
        }
#endif
        return healthy;
    }

private:
#ifdef GRAFITED_COREMIDI
    using Driver = backend::coremidi::CoreMidiInput;
#elif defined(GRAFITED_ALSA)
    using Driver = backend::alsa::AlsaMidiInput;
#endif
#if defined(GRAFITED_COREMIDI) || defined(GRAFITED_ALSA)
    struct Binding {
        std::string queue;
        unsigned index;
        std::unique_ptr<Driver> driver;
    };
    std::vector<Binding> drivers_;
#endif
};

}  // namespace grafite::daemon

#endif
