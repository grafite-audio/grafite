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

#include "../support/check.hpp"
#include "../support/signal_metrics.hpp"

#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <vector>

#include "grafite/dsp/oscillator.hpp"

using namespace grafite;
using namespace grafite::dsp;

namespace {

constexpr double pi = std::numbers::pi_v<double>;

std::vector<Sample> render(Waveform shape, const std::vector<Sample>& hz,
                           const std::vector<FrameCount>& blocks)
{
    OscillatorNode osc(2, shape);
    osc.prepare({48000, 64, 8});
    AudioBuffer frequency(1, 64), output(2, 64);
    std::array<ConstAudioBufferView, 1> inputs{frequency.view()};
    std::array<AudioBufferView, 1> outputs{output.view()};
    std::vector<Sample> result;
    for (auto n : blocks) {
        for (FrameCount i = 0; i < n; ++i) {
            frequency.view()(0, i) = hz[result.size() + i];
        }
        osc.process(ProcessContext(n, result.size(), inputs, outputs, {}, {}));
        for (FrameCount i = 0; i < n; ++i) {
            const auto v = outputs[0](0, i);
            GRAFITE_CHECK(std::isfinite(v) && std::abs(v) <= 1.000001);
            GRAFITE_CHECK(v == outputs[0](1, i));
            result.push_back(v);
        }
    }
    GRAFITE_CHECK(result.size() == hz.size());
    return result;
}

double energy(const std::vector<Sample>& signal, Waveform shape)
{
    // 48 samples at 7 kHz/48 kHz: valid harmonics occupy bins 7,
    // 14 (saw only), 21. Measure power in other positive-frequency bins.
    double sum = 0;
    for (unsigned k = 1; k <= 24; ++k) {
        if (k == 7 || k == 21 || (shape == Waveform::saw && k == 14)) {
            continue;
        }
        double re = 0, im = 0;
        for (unsigned i = 0; i < 48; ++i) {
            const double angle = 2 * pi * k * i / 48;
            re += signal[i] * std::cos(angle);
            im += signal[i] * std::sin(angle);
        }
        sum += re * re + im * im;
    }
    return sum;
}

double naive(Waveform shape, double phase)
{
    switch (shape) {
    case Waveform::sine: return std::sin(2 * pi * phase);
    case Waveform::saw: return 2 * phase - 1;
    case Waveform::square: return phase < 0.5 ? 1 : -1;
    case Waveform::triangle: return 4 * std::abs(phase - 0.5) - 1;
    }
    return 0;
}

void test_waveform(Waveform shape)
{
    const std::vector<Sample> hz(48, 7000);
    const auto a = render(shape, hz, {48});
    const auto b = render(shape, hz, {1, 7, 0, 16, 24});
    GRAFITE_CHECK(a == b);
    const auto partition_error = grafite::test::error_metrics(a, b);
    GRAFITE_CHECK(partition_error.nonfinite_pairs == 0);
    GRAFITE_CHECK_NEAR(partition_error.max_absolute, 0, 0);
    const auto stats = grafite::test::signal_metrics(a);
    GRAFITE_CHECK(stats.finite == a.size() && stats.nonfinite == 0);
    std::vector<Sample> reference;
    for (unsigned i = 0; i < 48; ++i) {
        reference.push_back(static_cast<Sample>(naive(shape, (i * 7 % 48) / 48.0)));
    }
    if (shape == Waveform::sine) {
        const auto error = grafite::test::error_metrics(a, reference);
        GRAFITE_CHECK(error.nonfinite_pairs == 0);
        GRAFITE_CHECK_NEAR(error.max_absolute, 0, 1e-6);
        GRAFITE_CHECK_NEAR(stats.rms, std::sqrt(0.5), 1e-6);
        GRAFITE_CHECK_NEAR(stats.dc, 0, 1e-6);
        GRAFITE_CHECK_NEAR(stats.peak, 1, 1e-6);
        for (unsigned i = 0; i < 48; ++i) {
            GRAFITE_CHECK(std::abs(a[i] - reference[i]) < 1e-6);
        }
    } else {
        GRAFITE_CHECK(energy(a, shape) < 0.1 * energy(reference, shape));
    }

    // Invalid samples silence and freeze phase.
    std::vector<Sample> f{440, 880, 12000, 0, 24000};
    const auto expected = render(shape, f, {5});
    f.insert(f.begin() + 2, std::numeric_limits<Sample>::quiet_NaN());
    f.insert(f.begin() + 3, 25000);
    f.insert(f.begin() + 4, -10);
    const auto actual = render(shape, f, {3, 5});
    GRAFITE_CHECK(actual[2] == 0 && actual[3] == 0 && actual[4] == 0);
    GRAFITE_CHECK(actual[0] == expected[0] && actual[1] == expected[1]);
    for (unsigned i = 2; i < expected.size(); ++i) {
        GRAFITE_CHECK(actual[i + 3] == expected[i]);
    }
}

}  // namespace

int main()
{
    for (auto shape : {Waveform::sine, Waveform::triangle,
                       Waveform::saw, Waveform::square}) {
        test_waveform(shape);
    }
}
