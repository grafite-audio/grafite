// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GRAFITE_DSP_NOISE_HPP
#define GRAFITE_DSP_NOISE_HPP

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>

#include "grafite/control/parameter_smoother.hpp"
#include "grafite/core/node.hpp"

namespace grafite::dsp {

enum class NoiseColor { white, pink };

/// Deterministic mono noise source. Both colors advance every sample;
/// color changes crossfade without restarting either sequence.
class NoiseNode final : public Node {
public:
    static constexpr ParameterId color_id{1};
    static constexpr double default_transition_seconds = 0.005;

    explicit NoiseNode(NoiseColor color = NoiseColor::white,
                       std::int64_t seed = 1,
                       double transition_seconds = default_transition_seconds)
        : parameters_({{color_id, "color", "Noise color", "", 0, 1,
                        static_cast<double>(color), {{0, "white"}, {1, "pink"}}}}),
          seed_(checked_seed(seed)), blend_(transition_seconds)
    {
        if (transition_seconds > 1)
            throw std::invalid_argument("Invalid noise transition duration");
        (void)add_audio_output(1);
        (void)add_event_input();
        reset();
    }

    [[nodiscard]] std::span<const ParameterDescriptor> parameter_descriptors(
        EventInputIndex index) const noexcept override
    {
        return index.value == 0 ? parameters_.descriptors() :
            std::span<const ParameterDescriptor>{};
    }

    [[nodiscard]] std::optional<double> parameter_target(
        EventInputIndex index, ParameterId id) const noexcept override
    {
        return index.value == 0 ? parameters_.target(id) : std::nullopt;
    }

    void prepare(const ProcessSpec& spec) override
    {
        blend_.prepare(spec.sample_rate);
        reset();
    }

    void reset() noexcept override
    {
        parameters_.reset();
        blend_.reset(parameters_.value(0));
        // PCG XSH-RR 64/32, fixed odd increment. Seed zero is valid.
        state_ = seed_ + increment_;
        (void)draw();
        counter_ = 0;
        sum_ = 0;
        for (auto& row : rows_) {
            row = draw();
            sum_ += row;
        }
    }

    [[nodiscard]] bool supports_realtime_reset() const noexcept override
    { return true; }

    void process(const ProcessContext& context) noexcept override
    {
        const auto events = context.event_input(EventInputIndex{0});
        auto output = context.audio_output(AudioOutputIndex{0});
        std::size_t cursor = 0;
        for (FrameCount i = 0; i < context.frames(); ++i) {
            while (cursor < events.size() && events[cursor].frame_offset() <= i) {
                if (events[cursor].frame_offset() == i &&
                    parameters_.apply(events[cursor]) == ParameterUpdate::applied)
                    initialize_smoother(events[cursor], color_id,
                                         parameters_.value(0), blend_);
                ++cursor;
            }
            blend_.set_target(parameters_.value(0));
            const double t = blend_.next();
            const auto white = draw();
            const auto replacement = draw(); // fixed draw count, including wrap
            counter_ = (counter_ + 1U) & 32767U;
            if (counter_) {
                const auto k = static_cast<std::size_t>(std::countr_zero(counter_));
                sum_ += replacement - rows_[k];
                rows_[k] = replacement;
            }
            // Exact integer running sum; both endpoints have a fixed
            // peak bound. No dynamic gain compensation or clipping.
            const double w = white * 0x1p-23;
            const double p = (sum_ + white) * 0x1p-27;
            output(0, i) = static_cast<Sample>(std::lerp(w, p, t));
        }
    }

private:
    static constexpr std::uint64_t increment_ = 1442695040888963407ULL;

    static std::uint64_t checked_seed(std::int64_t seed)
    {
        if (seed < 0 || seed > std::numeric_limits<std::uint32_t>::max())
            throw std::invalid_argument("Noise seed must be in [0, 4294967295]");
        return static_cast<std::uint64_t>(seed);
    }

    std::int32_t draw() noexcept
    {
        const auto old = state_;
        state_ = old * 6364136223846793005ULL + increment_;
        const auto x = static_cast<std::uint32_t>(((old >> 18U) ^ old) >> 27U);
        const auto r = static_cast<int>(old >> 59U);
        return static_cast<std::int32_t>(std::rotr(x, r) >> 8U) - 8388608;
    }

    ParameterBank parameters_;
    const std::uint64_t seed_;
    ParameterSmoother blend_;
    std::uint64_t state_ = 0;
    std::uint32_t counter_ = 0;
    std::array<std::int32_t, 15> rows_{};
    std::int32_t sum_ = 0;
};

} // namespace grafite::dsp

#endif // GRAFITE_DSP_NOISE_HPP
