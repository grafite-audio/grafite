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

#ifndef GRAFITE_BACKEND_COREAUDIO_COREAUDIO_INPUT_BACKEND_HPP
#define GRAFITE_BACKEND_COREAUDIO_COREAUDIO_INPUT_BACKEND_HPP

#ifdef __APPLE__

#include <AudioToolbox/AudioToolbox.h>
#include <CoreAudio/HostTime.h>
#include <CoreAudio/CoreAudio.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>

#include "grafite/core/audio_buffer.hpp"
#include "grafite/io/audio_input_sink.hpp"
#include "grafite/io/audio_stream_spec.hpp"
#include "grafite/io/detail/input_block_dispatch.hpp"

namespace grafite::io {

/// Minimal independent CoreAudio capture driver.
///
/// Uses the default input device at construction time. The sink must outlive
/// the backend. Device changes and permission management are future work.
class CoreAudioInputBackend {
public:
    CoreAudioInputBackend(
        AudioInputSink& sink,
        double sample_rate,
        FrameCount max_block_size
    )
        : stream_spec_{sample_rate, 1, max_block_size},
          sink_(sink)
    {
        if (!stream_spec_.valid()) {
            throw std::invalid_argument("Invalid input configuration");
        }

        AudioObjectPropertyAddress address{
            kAudioHardwarePropertyDefaultInputDevice,
            kAudioObjectPropertyScopeGlobal,
            kAudioObjectPropertyElementMain
        };
        UInt32 size = sizeof(device_);
        check(AudioObjectGetPropertyData(
            kAudioObjectSystemObject, &address, 0, nullptr,
            &size, &device_
        ), "Cannot query default input device");
        if (size != sizeof(device_) ||
            device_ == kAudioObjectUnknown) {
            throw std::runtime_error("No default input device");
        }

        AudioComponentDescription description{};
        description.componentType = kAudioUnitType_Output;
        description.componentSubType = kAudioUnitSubType_HALOutput;
        description.componentManufacturer = kAudioUnitManufacturer_Apple;
        const auto component = AudioComponentFindNext(
            nullptr, &description
        );
        if (component == nullptr ||
            AudioComponentInstanceNew(component, &unit_) != noErr) {
            throw std::runtime_error("Cannot create HAL input unit");
        }

        try {
            UInt32 enabled = 1;
            UInt32 disabled = 0;
            check(AudioUnitSetProperty(
                unit_, kAudioOutputUnitProperty_EnableIO,
                kAudioUnitScope_Input, 1, &enabled, sizeof(enabled)
            ), "Cannot enable HAL input");
            check(AudioUnitSetProperty(
                unit_, kAudioOutputUnitProperty_EnableIO,
                kAudioUnitScope_Output, 0, &disabled, sizeof(disabled)
            ), "Cannot disable HAL output");
            check(AudioUnitSetProperty(
                unit_, kAudioOutputUnitProperty_CurrentDevice,
                kAudioUnitScope_Global, 0, &device_, sizeof(device_)
            ), "Cannot select input device");

            AudioStreamBasicDescription format{};
            format.mSampleRate = sample_rate;
            format.mFormatID = kAudioFormatLinearPCM;
            format.mFormatFlags = kAudioFormatFlagIsFloat |
                kAudioFormatFlagIsPacked |
                kAudioFormatFlagIsNonInterleaved;
            format.mBitsPerChannel = 32;
            format.mChannelsPerFrame = 1;
            format.mFramesPerPacket = 1;
            format.mBytesPerFrame = sizeof(float);
            format.mBytesPerPacket = sizeof(float);

            check(AudioUnitSetProperty(
                unit_, kAudioUnitProperty_StreamFormat,
                kAudioUnitScope_Output, 1, &format, sizeof(format)
            ), "Cannot set HAL input format");

            AudioStreamBasicDescription actual{};
            size = sizeof(actual);
            check(AudioUnitGetProperty(
                unit_, kAudioUnitProperty_StreamFormat,
                kAudioUnitScope_Output, 1, &actual, &size
            ), "Cannot query HAL input format");
            if (size != sizeof(actual) ||
                actual.mSampleRate != sample_rate ||
                actual.mChannelsPerFrame != 1 ||
                actual.mFormatID != kAudioFormatLinearPCM ||
                (actual.mFormatFlags & kAudioFormatFlagIsFloat) == 0 ||
                (actual.mFormatFlags &
                    kAudioFormatFlagIsNonInterleaved) == 0 ||
                actual.mBitsPerChannel != 32 ||
                actual.mBytesPerFrame != sizeof(float)) {
                throw std::runtime_error("Unexpected HAL input format");
            }

            AURenderCallbackStruct callback{};
            callback.inputProc = &CoreAudioInputBackend::capture;
            callback.inputProcRefCon = this;
            check(AudioUnitSetProperty(
                unit_, kAudioOutputUnitProperty_SetInputCallback,
                kAudioUnitScope_Global, 0, &callback, sizeof(callback)
            ), "Cannot register HAL input callback");

            check(AudioUnitInitialize(unit_), "Cannot initialize HAL input");
            initialized_ = true;

            // AUHAL renders a native callback slice, independent of the
            // client's maximum DSP block size. Allocate before start.
            UInt32 maximum_frames = 0;
            size = sizeof(maximum_frames);
            check(AudioUnitGetProperty(
                unit_, kAudioUnitProperty_MaximumFramesPerSlice,
                kAudioUnitScope_Global, 0, &maximum_frames, &size
            ), "Cannot query HAL maximum render slice");
            if (size != sizeof(maximum_frames) || maximum_frames == 0 ||
                maximum_frames >
                    std::numeric_limits<UInt32>::max() / sizeof(Sample)) {
                throw std::runtime_error("Invalid HAL maximum render slice");
            }
            buffer_.resize(1, maximum_frames);
        } catch (...) {
            if (initialized_) {
                AudioUnitUninitialize(unit_);
                initialized_ = false;
            }
            AudioComponentInstanceDispose(unit_);
            unit_ = nullptr;
            throw;
        }
    }

    CoreAudioInputBackend(const CoreAudioInputBackend&) = delete;
    CoreAudioInputBackend& operator=(const CoreAudioInputBackend&) = delete;

    ~CoreAudioInputBackend() noexcept
    {
        if (running_) {
            AudioOutputUnitStop(unit_);
        }
        if (initialized_) {
            AudioUnitUninitialize(unit_);
        }
        if (unit_ != nullptr) {
            AudioComponentInstanceDispose(unit_);
        }
    }

    [[nodiscard]] AudioStreamSpec stream_spec() const noexcept
    {
        return stream_spec_;
    }

    /// Preallocated native render capacity, not the DSP block limit.
    [[nodiscard]] FrameCount native_render_capacity_frames() const noexcept
    {
        return buffer_.frames();
    }

    /// Last nonzero render status (including local callback validation).
    /// Readable during streaming; zero means no error recorded.
    [[nodiscard]] OSStatus last_render_status() const noexcept
    {
        return last_render_status_.load(std::memory_order_relaxed);
    }

    struct Diagnostics {
        std::uint64_t callbacks;
        std::uint64_t frames;
        std::uint64_t render_errors;
        std::uint64_t maximum_callback_gap_ns;
    };

    [[nodiscard]] Diagnostics diagnostics() const noexcept
    {
        return {
            callback_count_.load(std::memory_order_relaxed),
            captured_frames_.load(std::memory_order_relaxed),
            render_errors_.load(std::memory_order_relaxed),
            maximum_gap_ns_.load(std::memory_order_relaxed)
        };
    }

    void start()
    {
        if (!running_) {
            previous_host_time_ = 0;
            check(AudioOutputUnitStart(unit_), "Cannot start HAL input");
            running_ = true;
        }
    }

    void stop()
    {
        if (running_) {
            check(AudioOutputUnitStop(unit_), "Cannot stop HAL input");
            running_ = false;
        }
    }

private:
    static void check(OSStatus status, const char* message)
    {
        if (status != noErr) {
            throw std::runtime_error(message);
        }
    }

    static OSStatus capture(
        void* context,
        AudioUnitRenderActionFlags* flags,
        const AudioTimeStamp* timestamp,
        UInt32,
        UInt32 frames,
        AudioBufferList*
    )
    {
        auto& self = *static_cast<CoreAudioInputBackend*>(context);
        self.callback_count_.fetch_add(1, std::memory_order_relaxed);
        if (timestamp != nullptr &&
            (timestamp->mFlags & kAudioTimeStampHostTimeValid) != 0) {
            const auto host_time = timestamp->mHostTime;
            if (self.previous_host_time_ != 0 &&
                host_time > self.previous_host_time_) {
                const auto gap = AudioConvertHostTimeToNanos(
                    host_time - self.previous_host_time_
                );
                auto maximum = self.maximum_gap_ns_.load(
                    std::memory_order_relaxed
                );
                while (gap > maximum &&
                    !self.maximum_gap_ns_.compare_exchange_weak(
                        maximum, gap, std::memory_order_relaxed
                    )) {
                }
            }
            self.previous_host_time_ = host_time;
        }
        if (frames == 0) {
            return noErr;
        }

        // AUHAL requires the timestamp and complete frame count from
        // the input callback. Only split the successfully rendered data.
        const auto fail = [&self](OSStatus status) noexcept {
            self.last_render_status_.store(status, std::memory_order_relaxed);
            self.render_errors_.fetch_add(1, std::memory_order_relaxed);
            return status;
        };
        if (timestamp == nullptr) {
            return fail(kAudioUnitErr_InvalidParameter);
        }
        if (frames > self.buffer_.frames()) {
            return fail(kAudioUnitErr_TooManyFramesToProcess);
        }

        AudioBufferList list{};
        list.mNumberBuffers = 1;
        list.mBuffers[0].mNumberChannels = 1;
        const auto bytes = static_cast<UInt32>(frames * sizeof(Sample));
        list.mBuffers[0].mDataByteSize = bytes;
        list.mBuffers[0].mData = self.buffer_.channel(0);

        // Bus 1 is the AUHAL input element configured during setup.
        const OSStatus status = AudioUnitRender(
            self.unit_, flags, timestamp, 1, frames, &list
        );
        if (status != noErr) {
            return fail(status);
        }
        if (list.mNumberBuffers != 1 ||
            list.mBuffers[0].mNumberChannels != 1 ||
            list.mBuffers[0].mData == nullptr ||
            list.mBuffers[0].mDataByteSize < bytes) {
            return fail(kAudioUnitErr_InvalidParameter);
        }

        self.captured_frames_.fetch_add(frames, std::memory_order_relaxed);
        detail::deliver_input_blocks(
            self.sink_,
            ConstAudioBufferView(
                static_cast<const Sample*>(list.mBuffers[0].mData),
                1, frames, frames
            ),
            self.stream_spec_.max_block_size
        );
        return noErr;
    }

    std::atomic<std::uint64_t> callback_count_{0};
    std::atomic<std::uint64_t> captured_frames_{0};
    std::atomic<std::uint64_t> render_errors_{0};
    std::atomic<OSStatus> last_render_status_{noErr};
    std::atomic<std::uint64_t> maximum_gap_ns_{0};
    // Accessed only by the serial capture callback, except during start.
    std::uint64_t previous_host_time_ = 0;

    const AudioStreamSpec stream_spec_;
    AudioInputSink& sink_;
    AudioBuffer buffer_;
    AudioDeviceID device_ = kAudioObjectUnknown;
    AudioComponentInstance unit_ = nullptr;
    bool initialized_ = false;
    bool running_ = false;
};

}  // namespace grafite::io

#endif  // __APPLE__
#endif  // GRAFITE_BACKEND_COREAUDIO_COREAUDIO_INPUT_BACKEND_HPP
