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

#ifndef GRAFITE_BACKEND_ALSA_ALSA_BACKEND_HPP
#define GRAFITE_BACKEND_ALSA_ALSA_BACKEND_HPP

#include <alsa/asoundlib.h>

#include <string>
#include <vector>

namespace grafite::io::alsa {

enum class Direction { playback, capture };
enum class Format { float32, signed16 };

/// ALSA PCM name hint; an unspecified direction advertises both.
struct DeviceHint {
    std::string name;
    std::string description;
    bool playback;
    bool capture;
};

/// Discover configured PCM names (including software/plugin devices).
/// Hints are not a guarantee of availability or supported parameters.
[[nodiscard]] std::vector<DeviceHint> discover_devices();

/// Requested PCM configuration. Rate and sizes may be negotiated nearby;
/// channels, sample format and interleaved access are exact requirements.
struct PcmConfig {
    std::string device = "default";
    Direction direction = Direction::playback;
    Format format = Format::float32;
    unsigned int sample_rate = 48000;
    unsigned int channels = 2;
    snd_pcm_uframes_t period_frames = 512;
    snd_pcm_uframes_t buffer_frames = 2048;
};

/// Control-side PCM ownership and hardware parameter negotiation.
/// Streaming is managed by a separate owner; no public PCM handle.
/// Construction may throw. Destruction closes the PCM without throwing.
/// The applied configuration describes the PCM endpoint, not necessarily
/// the physical hardware behind a plugin such as "default" or "plug".
class AlsaPcm final {
public:
    explicit AlsaPcm(const PcmConfig& requested);
    ~AlsaPcm() noexcept;

    AlsaPcm(const AlsaPcm&) = delete;
    AlsaPcm& operator=(const AlsaPcm&) = delete;

    [[nodiscard]] const PcmConfig& config() const noexcept
    {
        return config_;
    }

private:
    friend class AlsaPlayback;
    friend class AlsaCapture;

    PcmConfig config_;
    snd_pcm_t* pcm_ = nullptr;
};

}  // namespace grafite::io::alsa

#endif  // GRAFITE_BACKEND_ALSA_ALSA_BACKEND_HPP
