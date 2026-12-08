// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once

#include <atomic>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "grafite/control/latest_snapshot.hpp"
#include "session_runtime.hpp"

namespace grafite::daemon {

/// Fixed startup plan of explicit emergency operations. The decorator is
/// downstream of OutputMute's input validation (called only for valid
/// blocks), upstream of the host's ingress. No arbitrary node lookup on
/// processing. Control owner serializes requests and snapshot reads.
class SessionEmergency final : public io::AudioProcessor {
public:
    using Command = std::uint32_t;
    static_assert(std::atomic<Command>::is_always_lock_free);
    static_assert(std::atomic<bool>::is_always_lock_free);

    struct Completion {
        Command completed_id = 0;
        std::uint64_t batches = 0, discarded_events = 0;
    };

    class Slot {
    public:
        [[nodiscard]] bool supported() const noexcept
        { return target_.has_value() || !queues_.empty(); }

        struct State {
            Command request_id;
            Completion completion;
            [[nodiscard]] bool pending() const noexcept
            { return request_id != completion.completed_id; }
        };

        // Single serialized control owner only.
        [[nodiscard]] State state() noexcept
        {
            return {requested_.load(std::memory_order_relaxed), snapshot_.read()};
        }

    private:
        friend class SessionEmergency;
        std::optional<ExecutionDomain::EmergencyTarget> target_;
        std::vector<event::ScheduledEventQueue*> queues_;
        std::atomic<Command> requested_{0};
        Completion completed_{};
        LatestSnapshot<Completion> snapshot_{Completion{}};
        bool publish_ = false;
    };

    explicit SessionEmergency(SessionRuntime& session)
        : inner_(session.host().processor())
    {
        for (const auto& queue : session.definition.event_inputs) {
            auto slot = std::make_unique<Slot>();
            const auto caps = session.built.resolved.event_input_capabilities(queue.input);
            // Never discard parameter events or unknown event families.
            if (caps.midi && !caps.parameter) {
                slot->queues_.push_back(session.built.runtime.event_queues.at(
                    queue.identity.id));
                for (const auto index : session.merged_indices(queue.identity.id))
                    slot->queues_.push_back(session.merged_queues.at(index));
                cancellations_.push_back(slot.get());
            }
            queues.emplace(queue.identity.id, std::move(slot));
        }
        for (const auto& graph : session.definition.graphs) {
            auto& group = modules[graph.identity.id];
            const auto& binding = session.built.runtime.bindings.graph(graph.identity.id);
            for (const auto& module : graph.modules) {
                auto slot = std::make_unique<Slot>();
                slot->target_ = session.host().bind_emergency_target(
                    binding.id, binding.ports.nodes.at(module.identity.id));
                if (slot->supported()) panics_.push_back(slot.get());
                group.emplace(module.identity.id, std::move(slot));
            }
        }
    }

    /// Control owner only. Accepted request IDs are per resource and
    /// coalesce by captured prefix, not a counted operation log.
    [[nodiscard]] std::optional<Command> request(Slot& slot) noexcept
    {
        if (!slot.supported()) return std::nullopt;
        const auto id = slot.requested_.load(std::memory_order_relaxed);
        if (id == std::numeric_limits<Command>::max()) return std::nullopt;
        slot.requested_.store(id + 1, std::memory_order_release);
        dirty_.store(true, std::memory_order_release);
        return id + 1;
    }

    void begin_render_batch(std::optional<io::HostTime> time) noexcept override
    { inner_.begin_render_batch(time); }
    void end_render_batch() noexcept override { inner_.end_render_batch(); }

    void process(std::span<const ConstAudioBufferView> inputs,
                 std::span<AudioBufferView> outputs,
                 FrameCount frames) noexcept override
    {
        if (!frames) return;
        // A request writes its ID before publishing dirty. If it arrives
        // during a scan, either it is captured now or dirty triggers the
        // next scan. No unbounded retries or producer-side queue writes.
        const bool scan = dirty_.exchange(false, std::memory_order_acq_rel);
        if (scan) {
            for (auto* slot : cancellations_) apply(*slot);
            for (auto* slot : panics_) apply(*slot);
        }
        inner_.process(inputs, outputs, frames);
        if (scan) {
            for (auto* slot : cancellations_) publish(*slot);
            for (auto* slot : panics_) publish(*slot);
        }
    }

    // Fixed after construction; control-side lookup only. The slots
    // and their borrowed targets/queues outlive driver processing.
    std::map<std::string, std::unique_ptr<Slot>> queues;
    std::map<std::string, std::map<std::string, std::unique_ptr<Slot>>> modules;

private:
    static void apply(Slot& slot) noexcept
    {
        const auto id = slot.requested_.load(std::memory_order_acquire);
        if (id == slot.completed_.completed_id) return;
        for (auto* queue : slot.queues_)
            slot.completed_.discarded_events += queue->discard_pending();
        if (slot.target_) slot.target_->apply();
        slot.completed_.completed_id = id;
        ++slot.completed_.batches;
        slot.publish_ = true;
    }

    static void publish(Slot& slot) noexcept
    {
        if (!slot.publish_) return;
        slot.snapshot_.write_buffer() = slot.completed_;
        slot.snapshot_.publish();
        slot.publish_ = false;
    }

    io::AudioProcessor& inner_;
    std::vector<Slot*> cancellations_, panics_;
    std::atomic<bool> dirty_{false};
};

} // namespace grafite::daemon
