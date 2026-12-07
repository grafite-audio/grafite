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

#ifndef GRAFITE_IO_DOMAIN_AUDIO_PROCESSOR_HPP
#define GRAFITE_IO_DOMAIN_AUDIO_PROCESSOR_HPP

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <stdexcept>
#include <vector>

#include "grafite/core/execution_domain.hpp"
#include "grafite/io/audio_processor.hpp"
#include "grafite/io/detail/audio_block_validation.hpp"
#include "grafite/io/event_ingress.hpp"

namespace grafite::io {

/// Binds backend buses to qualified audio ports of an execution domain.
///
/// All graph lookups and allocations occur during construction. The caller
/// must keep the domain alive and stationary for the adapter's lifetime.
/// Addresses follow backend bus order. Invalid addresses, routed inputs
/// and duplicate input bindings are rejected during setup. Unbound
/// external inputs are cleared; output fan-out to backend buses is valid.
class DomainAudioProcessor final : public AudioProcessor {
public:
    DomainAudioProcessor(
        ExecutionDomain& domain,
        const std::vector<DomainAudioInputAddress>& input_ids,
        const std::vector<DomainAudioOutputAddress>& output_ids,
        EventIngress* ingress = nullptr
    )
        : domain_(domain), ingress_(ingress)
    {
        if (ingress_ && !ingress_->matches(domain)) {
            throw std::invalid_argument("Event ingress owner mismatch");
        }
        inputs_.reserve(input_ids.size());
        outputs_.reserve(output_ids.size());

        for (std::size_t i = 0; i < input_ids.size(); ++i) {
            const auto address = input_ids[i];
            for (std::size_t j = 0; j < i; ++j) {
                if (input_ids[j].graph.value == address.graph.value &&
                    input_ids[j].port.value == address.port.value) {
                    throw std::invalid_argument(
                        "Duplicate domain backend input binding"
                    );
                }
            }
            inputs_.push_back(domain.qualified_audio_input_buffer(address));
        }

        for (const auto id : output_ids) {
            outputs_.push_back(domain.qualified_audio_output_buffer(id));
        }
    }

    void begin_render_batch(std::optional<HostTime> time) noexcept override
    {
        if (ingress_) ingress_->begin_render_batch(time);
    }

    void end_render_batch() noexcept override
    {
        if (ingress_) ingress_->end_render_batch();
    }

    /// Transfers one block between backend buffers and graph-owned buffers.
    ///
    /// Buffer counts and channel counts must match the configured buses.
    /// Invalid nonzero blocks are counted and rejected before DSP or ingress;
    /// silence only valid writable output prefixes. Read counters quiescent.
    /// Inputs are cleared before copying; outputs are overwritten after DSP.
    /// If supplied, the borrowed ingress clears and fills event inputs
    /// immediately before DSP; otherwise event inputs are caller-managed.
    void process(
        std::span<const ConstAudioBufferView> inputs,
        std::span<AudioBufferView> outputs,
        FrameCount frames
    ) noexcept override
    {
        if (!frames) return;
        if (frames > domain_.spec().max_block_size ||
            !detail::matching_buses(inputs,
                std::span<const AudioBufferView>(inputs_), frames) ||
            !detail::matching_buses(std::span<const AudioBufferView>(outputs),
                std::span<const ConstAudioBufferView>(outputs_), frames)) {
            ++invalid_blocks_;
            detail::silence_available(outputs, frames);
            return;
        }

        domain_.clear_audio_inputs(frames);

        for (std::size_t bus = 0; bus < inputs_.size(); ++bus) {
            const auto source = inputs[bus];
            const auto destination = inputs_[bus];

            for (ChannelCount channel = 0;
                 channel < destination.channels(); ++channel) {
                std::copy_n(
                    source.channel(channel),
                    frames,
                    destination.channel(channel)
                );
            }
        }

        if (ingress_) {
            ingress_->prepare_block(frames);
        }
        domain_.process(frames);

        for (std::size_t bus = 0; bus < outputs_.size(); ++bus) {
            const auto source = outputs_[bus];
            const auto destination = outputs[bus];

            for (ChannelCount channel = 0;
                 channel < source.channels(); ++channel) {
                std::copy_n(
                    source.channel(channel),
                    frames,
                    destination.channel(channel)
                );
            }
        }
    }

    [[nodiscard]] std::uint64_t invalid_blocks() const noexcept
    {
        return invalid_blocks_;
    }

private:
    std::uint64_t invalid_blocks_ = 0;
    ExecutionDomain& domain_;
    EventIngress* ingress_;
    std::vector<AudioBufferView> inputs_;
    std::vector<ConstAudioBufferView> outputs_;
};

}  // namespace grafite::io

#endif  // GRAFITE_IO_DOMAIN_AUDIO_PROCESSOR_HPP
