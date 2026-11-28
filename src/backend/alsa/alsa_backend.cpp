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

#include "grafite/backend/alsa/alsa_backend.hpp"

#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <utility>

namespace grafite::io::alsa {
namespace {

void check(int result, const char* operation)
{
    if (result < 0) {
        throw std::runtime_error(
            std::string(operation) + ": " + snd_strerror(result)
        );
    }
}

struct PcmCloser {
    void operator()(snd_pcm_t* pcm) const noexcept
    {
        snd_pcm_close(pcm);
    }
};

struct ParamsDeleter {
    void operator()(snd_pcm_hw_params_t* params) const noexcept
    {
        snd_pcm_hw_params_free(params);
    }
};

struct HintsDeleter {
    void operator()(void** hints) const noexcept
    {
        snd_device_name_free_hint(hints);
    }
};

std::string hint_string(const void* hint, const char* key)
{
    const std::unique_ptr<char, decltype(&std::free)> value(
        snd_device_name_get_hint(hint, key), &std::free
    );
    return value ? value.get() : "";
}

}  // namespace

std::vector<DeviceHint> discover_devices()
{
    void** raw = nullptr;
    check(snd_device_name_hint(-1, "pcm", &raw), "Discover PCM names");
    const std::unique_ptr<void*, HintsDeleter> hints(raw);
    std::vector<DeviceHint> devices;
    if (!hints) {
        return devices;
    }
    for (void** item = hints.get(); *item != nullptr; ++item) {
        auto name = hint_string(*item, "NAME");
        if (name.empty()) {
            continue;
        }
        auto description = hint_string(*item, "DESC");
        const auto io = hint_string(*item, "IOID");
        devices.push_back({
            std::move(name), std::move(description),
            io.empty() || io == "Output", io.empty() || io == "Input"
        });
    }
    return devices;
}

AlsaPcm::AlsaPcm(const PcmConfig& requested)
    : config_(requested)
{
    if (config_.device.empty() || config_.sample_rate == 0 ||
        config_.channels == 0 || config_.period_frames == 0 ||
        config_.buffer_frames <= config_.period_frames ||
        (config_.direction != Direction::playback &&
         config_.direction != Direction::capture) ||
        (config_.format != Format::float32 &&
         config_.format != Format::signed16)) {
        throw std::invalid_argument("Invalid ALSA PCM configuration");
    }

    snd_pcm_t* raw = nullptr;
    const auto stream = config_.direction == Direction::playback ?
        SND_PCM_STREAM_PLAYBACK : SND_PCM_STREAM_CAPTURE;
    check(snd_pcm_open(&raw, config_.device.c_str(), stream,
                       SND_PCM_NONBLOCK), "Open ALSA PCM");
    std::unique_ptr<snd_pcm_t, PcmCloser> pcm(raw);

    snd_pcm_hw_params_t* raw_params = nullptr;
    check(snd_pcm_hw_params_malloc(&raw_params), "Allocate PCM parameters");
    const std::unique_ptr<snd_pcm_hw_params_t, ParamsDeleter> params(
        raw_params
    );
    check(snd_pcm_hw_params_any(raw, params.get()), "Query PCM parameters");
    check(snd_pcm_hw_params_set_access(
        raw, params.get(), SND_PCM_ACCESS_RW_INTERLEAVED
    ), "Set PCM interleaved access");
    const auto format = config_.format == Format::float32 ?
        SND_PCM_FORMAT_FLOAT : SND_PCM_FORMAT_S16;
    check(snd_pcm_hw_params_set_format(raw, params.get(), format),
          "Set PCM sample format");
    check(snd_pcm_hw_params_set_channels(
        raw, params.get(), config_.channels
    ), "Set PCM channels");

    int dir = 0;
    check(snd_pcm_hw_params_set_rate_near(
        raw, params.get(), &config_.sample_rate, &dir
    ), "Negotiate PCM sample rate");
    dir = 0;
    check(snd_pcm_hw_params_set_period_size_near(
        raw, params.get(), &config_.period_frames, &dir
    ), "Negotiate PCM period");
    check(snd_pcm_hw_params_set_buffer_size_near(
        raw, params.get(), &config_.buffer_frames
    ), "Negotiate PCM buffer");
    check(snd_pcm_hw_params(raw, params.get()), "Apply PCM parameters");

    // Query the applied configuration instead of trusting intermediate
    // values returned while negotiating dependent constraints.
    check(snd_pcm_hw_params_current(raw, params.get()),
          "Read applied PCM parameters");
    dir = 0;
    check(snd_pcm_hw_params_get_rate(
        params.get(), &config_.sample_rate, &dir
    ), "Read PCM sample rate");
    dir = 0;
    check(snd_pcm_hw_params_get_period_size(
        params.get(), &config_.period_frames, &dir
    ), "Read PCM period");
    check(snd_pcm_hw_params_get_buffer_size(
        params.get(), &config_.buffer_frames
    ), "Read PCM buffer");
    unsigned int channels = 0;
    snd_pcm_format_t actual_format = SND_PCM_FORMAT_UNKNOWN;
    snd_pcm_access_t access = SND_PCM_ACCESS_RW_INTERLEAVED;
    check(snd_pcm_hw_params_get_channels(params.get(), &channels),
          "Read PCM channels");
    check(snd_pcm_hw_params_get_format(params.get(), &actual_format),
          "Read PCM sample format");
    check(snd_pcm_hw_params_get_access(params.get(), &access),
          "Read PCM access");
    if (channels != config_.channels || actual_format != format ||
        access != SND_PCM_ACCESS_RW_INTERLEAVED ||
        config_.sample_rate == 0 || config_.period_frames == 0 ||
        config_.buffer_frames <= config_.period_frames) {
        throw std::runtime_error("Unexpected applied PCM configuration");
    }

    pcm_ = pcm.release();
}

AlsaPcm::~AlsaPcm() noexcept
{
    if (pcm_ != nullptr) {
        snd_pcm_close(pcm_);
    }
}

}  // namespace grafite::io::alsa
