// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <vector>

#include "grafite/control/latest_snapshot.hpp"
#include "session_runtime.hpp"

namespace grafite::daemon {

/// One-shot, setup-bound session publication. The processing owner
/// samples all exposed targets after a successful DSP block; one control
/// owner consumes a coherent latest-value snapshot. No live control-side
/// reads of DSP state. The host and wrapped processor must outlive this
/// decorator. Recreate it for a new run, not across a host reset.
class SessionAppliedState final : public io::AudioProcessor {
public:
    static constexpr std::size_t max_targets = 2048;

    struct Snapshot {
        std::uint64_t sequence = 0;
        FrameIndex frame_end = 0;
        std::vector<std::optional<double>> values;
    };

    SessionAppliedState(SessionRuntime& session, io::AudioProcessor& inner,
                        FrameCount interval_frames)
        : host_(session.host()), inner_(inner), interval_(interval_frames)
    {
        if (!interval_)
            throw std::invalid_argument("Invalid applied snapshot interval");
        const auto& resolved = session.built.resolved;
        if (resolved.parameters.size() > max_targets)
            throw std::invalid_argument("Session exceeds applied target limit");
        targets_.reserve(resolved.parameters.size());
        for (const auto& [address, descriptor] : resolved.parameters) {
            const auto& binding = resolved.parameter_bindings.at(address);
            const auto& graph = session.built.runtime.bindings.graph(
                std::get<0>(address));
            indices_.emplace(address, targets_.size());
            targets_.push_back(host_.bind_parameter_target(
                graph.id, graph.ports.nodes.at(binding.module),
                binding.event_input, descriptor.id));
        }
        mailbox_ = std::make_unique<LatestSnapshot<Snapshot>>(Snapshot{
            0, 0, std::vector<std::optional<double>>(targets_.size())});
    }

    /// Control owner only. Reference stable until the next read().
    [[nodiscard]] const Snapshot& read() noexcept { return mailbox_->read(); }

    /// Symbolic lookup on the control owner, never on the processing path.
    [[nodiscard]] std::optional<double> value(
        const Snapshot& snapshot, const session::ParameterAddress& address) const
    {
        return snapshot.values.at(indices_.at(address));
    }

    void begin_render_batch(std::optional<io::HostTime> time) noexcept override
    { inner_.begin_render_batch(time); }
    void end_render_batch() noexcept override { inner_.end_render_batch(); }

    void process(std::span<const ConstAudioBufferView> inputs,
                 std::span<AudioBufferView> outputs,
                 FrameCount frames) noexcept override
    {
        if (!frames) return;
        const auto before = host_.processing_frame_position();
        inner_.process(inputs, outputs, frames);
        const auto end = host_.processing_frame_position();
        if (end == before) return; // rejected block; no false publication
        if (sequence_ && end - last_frame_ < interval_) return;

        auto& next = mailbox_->write_buffer();
        for (std::size_t i = 0; i < targets_.size(); ++i)
            next.values[i] = targets_[i].read();
        next.frame_end = end;
        next.sequence = ++sequence_;
        last_frame_ = end;
        mailbox_->publish();
    }

private:
    runtime::RuntimeHost& host_;
    io::AudioProcessor& inner_;
    const FrameCount interval_;
    std::vector<ExecutionDomain::ParameterTarget> targets_;
    std::map<session::ParameterAddress, std::size_t> indices_;
    std::unique_ptr<LatestSnapshot<Snapshot>> mailbox_;
    std::uint64_t sequence_ = 0;
    FrameIndex last_frame_ = 0;
};

} // namespace grafite::daemon
