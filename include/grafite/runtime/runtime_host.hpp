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

#ifndef GRAFITE_RUNTIME_RUNTIME_HOST_HPP
#define GRAFITE_RUNTIME_RUNTIME_HOST_HPP

#include <memory>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

#include "grafite/io/domain_audio_processor.hpp"

namespace grafite::runtime {

template <typename Driver> class RuntimeSession;

/// Control-side owner of one fixed execution domain, clock, event ingress
/// and backend-independent bus adapter. No device, server or instrument
/// dependency. Addresses and bus widths are fixed for the prepared lifetime.
/// Exactly one control owner and one serial processing owner. All producers
/// and the processing owner must be quiescent for reset or destruction.
/// RuntimeSession manages the driver lifecycle; processor decorators and
/// producer adapters may borrow the host and must not outlive it.
class RuntimeHost final {
public:
    RuntimeHost(ExecutionDomain domain,
                const std::vector<DomainAudioInputAddress>& inputs,
                const std::vector<DomainAudioOutputAddress>& outputs)
        : domain_(std::move(domain)), clock_(domain_.spec().sample_rate),
          ingress_(domain_), processor_(domain_, inputs, outputs, &ingress_)
    {
        ingress_.attach_clock(clock_);
    }

    RuntimeHost(const RuntimeHost&) = delete;
    RuntimeHost& operator=(const RuntimeHost&) = delete;

    [[nodiscard]] const ProcessSpec& spec() const noexcept
    {
        return domain_.spec();
    }

    [[nodiscard]] std::size_t graph_count() const noexcept
    {
        return domain_.graph_count();
    }

    /// Safe clock publication, including while processing.
    [[nodiscard]] const io::ProcessingClock& clock() const noexcept
    {
        return clock_;
    }

    /// Bind the primary producer queue for an external event input.
    /// Setup only; bindings are sealed when the first session starts.
    [[nodiscard]] event::ScheduledEventQueue& add_event_input(
        DomainEventInputAddress address, std::size_t capacity)
    {
        require_setup();
        return ingress_.add_input(address, capacity);
    }

    /// Add a separately owned producer queue to an existing input.
    /// Setup only; the consumer merges by absolute frame and source order.
    [[nodiscard]] event::ScheduledEventQueue& add_event_source(
        DomainEventInputAddress address, std::size_t capacity)
    {
        require_setup();
        return ingress_.add_source(address, capacity);
    }

    /// Resolve an explicitly advertised emergency operation at setup.
    /// The handle is borrowed, valid only for this prepared stationary
    /// host and callable only on the processing owner between blocks.
    [[nodiscard]] std::optional<ExecutionDomain::EmergencyTarget>
    bind_emergency_target(DomainGraphId graph, NodeId node)
    {
        require_setup();
        return domain_.bind_emergency_target(graph, node);
    }

    /// Resolve a borrowed read-only target before first start. The
    /// processing owner (or a quiescent caller) may inspect the handle.
    [[nodiscard]] ExecutionDomain::ParameterTarget bind_parameter_target(
        DomainGraphId graph, NodeId node, EventInputIndex input,
        ParameterId parameter) const
    {
        require_setup();
        return domain_.bind_parameter_target(graph, node, input, parameter);
    }

    /// Processing owner only, or all owners quiescent. This is the
    /// exclusive frame end after processing, not a live control read.
    [[nodiscard]] FrameIndex processing_frame_position() const noexcept
    {
        return domain_.frame_position();
    }

    /// Resolve a diagnostic view before first start. The processing owner
    /// may read it after the adapter processes a block, or the control
    /// owner while stopped. Never inspect it concurrently with processing.
    [[nodiscard]] ConstAudioBufferView diagnostic_audio(
        DomainAudioOutputAddress address) const
    {
        require_setup();
        return domain_.qualified_audio_output_buffer(address);
    }

    /// Borrow the event input view for an audio-owner diagnostic decorator.
    /// Do not write to it: ingress is the exclusive event buffer writer.
    [[nodiscard]] event::EventBufferView diagnostic_events(
        DomainEventInputAddress address)
    {
        require_setup();
        return domain_.qualified_event_input_buffer(address);
    }

    /// Setup-side adapter reference. A session's driver (possibly through
    /// decorators) is the exclusive caller; no concurrent process calls.
    [[nodiscard]] io::AudioProcessor& processor() noexcept { return processor_; }

    /// Control owner only, not a publication mechanism.
    [[nodiscard]] bool running() const noexcept { return running_; }

    [[nodiscard]] FrameIndex stopped_frame_position() const
    {
        require_stopped();
        return domain_.frame_position();
    }

    /// Control owner only, with all processing and producers quiescent.
    /// Address refers to this build, not a persistent ID. Unsupported
    /// target inspection returns nullopt; never substitute a default.
    [[nodiscard]] std::optional<double> stopped_parameter_target(
        DomainGraphId graph, NodeId node, EventInputIndex input,
        ParameterId parameter) const
    {
        require_stopped();
        const auto& compiled = domain_.graph(graph);
        for (std::size_t i = 0; i < compiled.node_count(); ++i) {
            const auto& candidate = compiled.node(i);
            if (candidate.id() == node)
                return candidate.parameter_target(input, parameter);
        }
        throw std::invalid_argument("Unknown runtime node");
    }

    /// All owners quiescent. Clear DSP state, frame timeline, queued events
    /// and clock together. Stable bus views/queues and bindings are retained.
    /// A newly constructed driver/session is needed for another run.
    void reset()
    {
        require_stopped();
        ingress_.reset();
        domain_.reset();
        reset_required_ = false;
    }

private:
    template <typename Driver> friend class RuntimeSession;

    void require_stopped() const
    {
        if (running_) throw std::logic_error("Runtime host is running");
    }

    void require_setup() const
    {
        if (sealed_) throw std::logic_error("Runtime host bindings are sealed");
    }

    void begin_run()
    {
        require_stopped();
        if (reset_required_)
            throw std::logic_error("Reset runtime host before another run");
        sealed_ = running_ = reset_required_ = true;
    }

    void end_run() noexcept { running_ = false; }

    ExecutionDomain domain_;
    io::ProcessingClock clock_;
    io::EventIngress ingress_;
    io::DomainAudioProcessor processor_;
    bool running_ = false, sealed_ = false, reset_required_ = false;
};

enum class SessionState { prepared, running, stopped, failed };

/// Scoped owner of one prepared native (or test/offline) driver.
/// Driver must provide start(), stop(), and a nonthrowing destructor that
/// quiesces all callbacks/workers even after a start/stop failure.
/// Optional wait() joins a finite driver after natural completion.
/// Construct after processor decorators and before event sources; destroy
/// sources first. The host/decorators outlive the session. Single control
/// owner; running status tracks ownership, not hardware health.
/// One-shot by design, including failure. Recreate driver after host reset.
template <typename Driver>
class RuntimeSession final {
public:
    RuntimeSession(RuntimeHost& host, std::unique_ptr<Driver> driver)
        : host_(host), driver_(std::move(driver))
    {
        if (!driver_) throw std::invalid_argument("Null runtime driver");
    }

    RuntimeSession(const RuntimeSession&) = delete;
    RuntimeSession& operator=(const RuntimeSession&) = delete;

    ~RuntimeSession() noexcept
    {
        if (state_ == SessionState::running) {
            driver_.reset(); // driver RAII must stop before releasing host
            host_.end_run();
        }
    }

    [[nodiscard]] SessionState state() const noexcept { return state_; }

    /// Backend-specific diagnostics/configuration only. Do not invoke
    /// lifecycle methods directly or inspect live non-atomic diagnostics.
    [[nodiscard]] Driver& driver()
    {
        if (!driver_) throw std::logic_error("Runtime driver unavailable");
        return *driver_;
    }

    void start()
    {
        if (state_ != SessionState::prepared)
            throw std::logic_error("Runtime session is one-shot");
        host_.begin_run();
        state_ = SessionState::running;
        try {
            driver_->start();
        } catch (...) {
            fail();
            throw;
        }
    }

    void stop()
    {
        if (state_ == SessionState::stopped) return;
        finish([this] { driver_->stop(); });
    }

    void wait() requires requires(Driver& driver) { driver.wait(); }
    {
        if (state_ == SessionState::stopped) return;
        finish([this] { driver_->wait(); });
    }

private:
    template <typename Operation>
    void finish(Operation operation)
    {
        if (state_ != SessionState::running)
            throw std::logic_error("Runtime session is not running");
        try {
            operation(); // synchronous quiescence required on success
        } catch (...) {
            fail();
            throw;
        }
        host_.end_run();
        state_ = SessionState::stopped;
    }

    void fail() noexcept
    {
        driver_.reset();
        host_.end_run();
        state_ = SessionState::failed;
    }

    RuntimeHost& host_;
    std::unique_ptr<Driver> driver_;
    SessionState state_ = SessionState::prepared;
};

}  // namespace grafite::runtime

#endif  // GRAFITE_RUNTIME_RUNTIME_HOST_HPP
