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
#include "grafite/dsp/dynamic_oscillator.hpp"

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

using event::Event;
using event::ParameterEvent;
constexpr auto wave_id = DynamicOscillatorNode::waveform_id;

std::vector<Sample> dynamic_render(
    DynamicWaveform initial, double seconds, const std::vector<Sample>& hz,
    const std::vector<FrameCount>& blocks, const std::vector<Event>& changes = {})
{
    DynamicOscillatorNode osc(2, initial, seconds);
    osc.prepare({48000, 64, 32});
    AudioBuffer frequency(1, 64), output(2, 64);
    const std::array<ConstAudioBufferView, 1> inputs{frequency.view()};
    std::array<AudioBufferView, 1> outputs{output.view()};
    std::vector<Sample> result;
    for (auto n : blocks) {
        const auto start = result.size();
        GRAFITE_CHECK(n <= 64 && start + n <= hz.size());
        for (FrameCount i = 0; i < n; ++i)
            frequency.view()(0, i) = hz[start + i];
        std::vector<Event> local;
        for (const auto& event : changes)
            if (event.frame_offset() >= start && event.frame_offset() < start + n)
                local.push_back(event.with_frame_offset(event.frame_offset() - start));
        const std::array<event::ConstEventBufferView, 1> events{{
            {local.data(), local.size()}
        }};
        osc.process(ProcessContext(n, start, inputs, outputs, events, {}));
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

double residual_energy(const std::vector<Sample>& signal)
{
    // At 7 kHz, allow every harmonic below Nyquist and exclude DC.
    double sum = 0;
    for (unsigned k = 1; k <= 24; ++k) {
        if (k == 7 || k == 14 || k == 21) continue;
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

void test_dynamic_shapes()
{
    const std::vector<Sample> hz(48, 7000);
    for (std::size_t k = 0; k < dynamic_waveform_keys.size(); ++k) {
        const auto shape = static_cast<DynamicWaveform>(k);
        GRAFITE_CHECK(dynamic_waveform_from_key(dynamic_waveform_keys[k]) == shape);
        const auto a = dynamic_render(shape, 0.005, hz, {48});
        GRAFITE_CHECK(a == dynamic_render(shape, 0.005, hz, {1, 7, 0, 16, 24}));
        if (k < 4)
            GRAFITE_CHECK(a == render(static_cast<Waveform>(k), hz, {48}));

        // Exact polarity/mixture definitions and pulse residual comparison.
        if (shape == DynamicWaveform::reverse_saw) {
            const auto saw = render(Waveform::saw, hz, {48});
            for (std::size_t i = 0; i < a.size(); ++i)
                GRAFITE_CHECK(a[i] == -saw[i]);
        }
        if (shape == DynamicWaveform::triangle_saw) {
            const auto saw = render(Waveform::saw, hz, {48});
            const auto tri = render(Waveform::triangle, hz, {48});
            for (std::size_t i = 0; i < a.size(); ++i)
                GRAFITE_CHECK_NEAR(a[i], 0.5 * (saw[i] + tri[i]), 1e-7);
        }
        if (shape == DynamicWaveform::wide_pulse ||
            shape == DynamicWaveform::narrow_pulse) {
            const double duty = shape == DynamicWaveform::wide_pulse ? 0.25 : 0.125;
            std::vector<Sample> raw;
            for (unsigned i = 0; i < 48; ++i)
                raw.push_back((i * 7 % 48) / 48.0 < duty ? 1 : -1);
            GRAFITE_CHECK(residual_energy(a) < 0.1 * residual_energy(raw));
            const auto stats = grafite::test::signal_metrics(a);
            GRAFITE_CHECK_NEAR(stats.dc, 2 * duty - 1, 1e-6);
        }

        // Rapid modulation and endpoints, including overlapping pulse BLEPs.
        const std::vector<Sample> varied{0, 1, 440, 23000, 24000, 12345, 50,
            0, 23999, 500, 22000, 10, 0, 24000};
        const auto expected = dynamic_render(shape, 0.005, varied, {14});
        auto invalid = varied;
        invalid.insert(invalid.begin() + 4, {
            std::numeric_limits<Sample>::quiet_NaN(), -1, 24001});
        const auto actual = dynamic_render(shape, 0.005, invalid, {4, 13});
        for (std::size_t i = 0; i < expected.size(); ++i)
            GRAFITE_CHECK(actual[i + (i >= 4 ? 3 : 0)] == expected[i]);
        GRAFITE_CHECK(actual[4] == 0 && actual[5] == 0 && actual[6] == 0);
    }
}

void test_dynamic_transitions()
{
    // At phase zero with zero frequency: sine=0, square=1, saw=-1.
    const std::vector<Sample> frozen(12, 0);
    const std::vector<Event> changes{
        ParameterEvent::make(2, wave_id, 3),
        ParameterEvent::make(4, wave_id, 2),
        ParameterEvent::make(5, wave_id, 2), // no restart
        ParameterEvent::make(5, wave_id, 3),
        ParameterEvent::make(5, wave_id, 2), // coalesced, still no restart
        ParameterEvent::make(6, wave_id, 2.5), // rejected
        ParameterEvent::make_initial(8, wave_id, 0),
        ParameterEvent::make(9, wave_id, 3),
        ParameterEvent::make(9, wave_id, 2) // last valid target wins
    };
    const auto a = dynamic_render(DynamicWaveform::sine, 4.0 / 48000,
                                  frozen, {12}, changes);
    const std::vector<Sample> expected{0, 0, 0.25F, 0.5F, 0.125F, -0.25F,
        -0.625F, -1, 0, -0.25F, -0.5F, -0.75F};
    GRAFITE_CHECK(a == expected);
    GRAFITE_CHECK(a == dynamic_render(DynamicWaveform::sine, 4.0 / 48000,
                                     frozen, {3, 0, 1, 2, 6}, changes));
    GRAFITE_CHECK(a == dynamic_render(DynamicWaveform::sine, 4.0 / 48000,
                                     frozen, std::vector<FrameCount>(12, 1), changes));

    // No reset on a waveform switch, compared with continuously advancing
    // fixed-waveform references over an identical frequency trajectory.
    const std::vector<Sample> hz{440, 800, 880, 1500, 0, 7000, 550, 1600,
                                 123, 24000, 440, 0};
    const auto sine = render(Waveform::sine, hz, {12});
    const auto saw = render(Waveform::saw, hz, {12});
    const std::vector<Event> step{ParameterEvent::make(3, wave_id, 2)};
    const auto switched = dynamic_render(DynamicWaveform::sine, 0, hz, {12}, step);
    const auto faded = dynamic_render(DynamicWaveform::sine, 4.0 / 48000,
                                      hz, {4, 8}, step);
    for (std::size_t i = 0; i < hz.size(); ++i) {
        GRAFITE_CHECK(switched[i] == (i < 3 ? sine[i] : saw[i]));
        const double t = i < 3 ? 0 : (i >= 6 ? 1 : (i - 2) / 4.0);
        GRAFITE_CHECK_NEAR(faded[i], (1 - t) * sine[i] + t * saw[i], 1e-7);
    }

    // Invalid frequencies silence and freeze phase, not control time.
    auto bad = frozen;
    bad[2] = bad[3] = bad[4] = -1;
    const auto silence = dynamic_render(DynamicWaveform::sine, 4.0 / 48000,
        bad, {12}, {ParameterEvent::make(2, wave_id, 3)});
    GRAFITE_CHECK(silence[2] == 0 && silence[3] == 0 && silence[4] == 0 &&
                  silence[5] == 1);

    // Reset cancels an active transition, restores the configured code,
    // and resets phase. Inspect the authoritative target, not the blend.
    DynamicOscillatorNode osc(1, DynamicWaveform::triangle);
    osc.prepare({48000, 64, 8});
    AudioBuffer input(1, 1), output(1, 1);
    input.view()(0, 0) = 0;
    const std::array<ConstAudioBufferView, 1> in{input.view()};
    std::array<AudioBufferView, 1> out{output.view()};
    const auto update = ParameterEvent::make(0, wave_id, 2);
    const std::array<event::ConstEventBufferView, 1> events{{{&update, 1}}};
    osc.process(ProcessContext(1, 0, in, out, events, {}));
    GRAFITE_CHECK(osc.parameter_target(EventInputIndex{0}, wave_id) == 2);
    osc.reset();
    GRAFITE_CHECK(osc.parameter_target(EventInputIndex{0}, wave_id) == 1);
    const std::array<event::ConstEventBufferView, 1> empty{};
    osc.process(ProcessContext(1, 0, in, out, empty, {}));
    GRAFITE_CHECK(output.view()(0, 0) == 1);
}

}  // namespace

int main()
{
    for (auto shape : {Waveform::sine, Waveform::triangle,
                       Waveform::saw, Waveform::square}) {
        test_waveform(shape);
    }
    test_dynamic_shapes();
    test_dynamic_transitions();
}
