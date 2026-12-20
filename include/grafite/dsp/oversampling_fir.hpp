// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GRAFITE_DSP_OVERSAMPLING_FIR_HPP
#define GRAFITE_DSP_OVERSAMPLING_FIR_HPP

#include <array>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace grafite::dsp::detail {

// A mirrored ring gives a contiguous newest-first history without
// moving samples or dividing in each dot product. Length is immutable
// for the prepared owner and never exceeds Capacity.
template<unsigned Capacity>
struct FirHistory {
    std::array<double, 2 * Capacity> data{};
    unsigned head = 0;

    void push(double x, unsigned length) noexcept
    {
        head = head ? head - 1 : length - 1;
        data[head] = data[head + length] = x;
    }

    [[nodiscard]] const double* newest() const noexcept
    {
        return data.data() + head;
    }
};

// Fixed-factor, streaming, symmetric Blackman-windowed sinc pair.
// Low-rate time is the owner timeline. Interpolation evaluates each
// polyphase branch; decimation is evaluated only at high-rate phase 0.
// Both FIRs have 32 low-rate samples of group delay, total 64.
// All histories and coefficients have fixed storage and no allocation.
class FixedOversamplingFir {
public:
    static constexpr unsigned input_delay_frames = 32;
    static constexpr unsigned latency_frames = 64;
    static constexpr unsigned maximum_factor = 4;
    static constexpr unsigned phase_taps = 65;
    static constexpr unsigned maximum_taps = 257;

    struct Channel {
        FirHistory<phase_taps> input;
        FirHistory<maximum_taps> output;
    };

    explicit FixedOversamplingFir(unsigned factor)
        : factor_(factor)
    {
        if (factor != 2 && factor != 4)
            throw std::invalid_argument("Oversampling factor must be 2 or 4");
        length_ = latency_frames * factor + 1;
        constexpr double pi = std::numbers::pi_v<double>;
        const unsigned center = (length_ - 1) / 2;
        const double fc = 0.44 / factor;
        double sum = 0;
        for (unsigned i = 0; i <= center; ++i) {
            const double n = static_cast<double>(i) - center;
            const double a = 2 * pi * i / (length_ - 1);
            // Set the Blackman endpoints exactly zero.
            const double w = i == 0 ? 0 :
                0.42 - 0.5 * std::cos(a) + 0.08 * std::cos(2 * a);
            const double sinc = n == 0 ? 2 * fc :
                std::sin(2 * pi * fc * n) / (pi * n);
            const double h = w * sinc;
            taps_[i] = taps_[length_ - 1 - i] = h;
            sum += i == center ? h : 2 * h;
        }
        for (unsigned i = 0; i < length_; ++i) {
            taps_[i] /= sum;
            phases_[i % factor][i / factor] = factor * taps_[i];
        }
    }

    [[nodiscard]] unsigned factor() const noexcept { return factor_; }

    void push_input(Channel& c, double x) const noexcept
    {
        c.input.push(x, phase_taps);
    }

    [[nodiscard]] double interpolate(const Channel& c,
                                     unsigned phase) const noexcept
    {
        const auto* x = c.input.newest();
        const auto& h = phases_[phase];
        double sum = 0;
        for (unsigned j = 0; j < phase_taps; ++j)
            sum += h[j] * x[j];
        return sum;
    }

    void push_output(Channel& c, double x) const noexcept
    {
        c.output.push(x, length_);
    }

    [[nodiscard]] double decimate(const Channel& c) const noexcept
    {
        const auto* x = c.output.newest();
        const unsigned center = (length_ - 1) / 2;
        double sum = taps_[center] * x[center];
        for (unsigned j = 0; j < center; ++j)
            sum += taps_[j] * (x[j] + x[length_ - 1 - j]);
        return sum;
    }

private:
    const unsigned factor_;
    unsigned length_ = 0;
    std::array<double, maximum_taps> taps_{};
    std::array<std::array<double, phase_taps>, maximum_factor> phases_{};
};

} // namespace grafite::dsp::detail

#endif // GRAFITE_DSP_OVERSAMPLING_FIR_HPP
