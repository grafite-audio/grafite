// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "grafite/runtime/runtime_host.hpp"
#include "../common/service/json.hpp"

namespace grafite::daemon {

// Private diagnostic tap: processing owner writes a finite prefix, control
// owner reads/exports only after stop and join. Never reset or reuse.
class SignalCapture final : public io::AudioProcessor {
public:
    static constexpr std::size_t max_bytes = 16 * 1024 * 1024;
    static constexpr std::size_t max_samples = max_bytes / sizeof(Sample);
    static_assert(sizeof(Sample) == 4 &&
                  std::numeric_limits<Sample>::is_iec559);

    SignalCapture(runtime::RuntimeHost& host, io::AudioProcessor& inner,
                  std::vector<ChannelCount> widths, FrameCount capacity)
        : host_(host), inner_(inner), widths_(std::move(widths)),
          capacity_(capacity)
    {
        if (host_.stopped_frame_position() != 0 || !capacity_)
            throw std::invalid_argument("Capture requires a fresh timeline and capacity");
        for (auto width : widths_) {
            if (!width || width > max_samples - channels_)
                throw std::invalid_argument("Invalid capture bus width");
            channels_ += width;
        }
        if (!channels_ || capacity_ > max_samples / channels_)
            throw std::invalid_argument("Capture exceeds 16 MiB sample budget");
        samples_.resize(capacity_ * channels_);
    }

    void begin_render_batch(std::optional<io::HostTime> time) noexcept override
    { inner_.begin_render_batch(time); }
    void end_render_batch() noexcept override { inner_.end_render_batch(); }

    void process(std::span<const ConstAudioBufferView> inputs,
                 std::span<AudioBufferView> outputs,
                 FrameCount frames) noexcept override
    {
        const auto before = host_.processing_frame_position();
        inner_.process(inputs, outputs, frames);
        if (!frames) return;
        const auto end = host_.processing_frame_position();
        if (end < before || end - before != frames ||
            outputs.size() != widths_.size()) {
            ++invalid_blocks_;
            return;
        }
        for (std::size_t i = 0; i < widths_.size(); ++i) {
            if (outputs[i].channels() != widths_[i] ||
                !outputs[i].valid_for(frames)) {
                ++invalid_blocks_;
                return;
            }
        }
        if (invalid_blocks_) return; // never present a gapped prefix as contiguous
        if (captured_ == capacity_) return;
        if (before != captured_) {
            ++invalid_blocks_;
            return;
        }
        const auto count = std::min(frames, capacity_ - captured_);
        auto* dst = samples_.data() + captured_ * channels_;
        for (FrameCount i = 0; i < count; ++i)
            for (const auto& bus : outputs)
                for (ChannelCount ch = 0; ch < bus.channels(); ++ch)
                    *dst++ = bus(ch, i);
        captured_ += count;
    }

    // Control owner only, after synchronous quiescence.
    [[nodiscard]] FrameCount captured_frames() const
    { require_stopped(); return captured_; }
    [[nodiscard]] std::uint64_t invalid_blocks() const
    { require_stopped(); return invalid_blocks_; }
    [[nodiscard]] std::span<const Sample> samples() const
    {
        require_stopped();
        return {samples_.data(), captured_ * channels_};
    }

    // Trusted local diagnostic directory, never overwrite existing paths.
    // The metadata file is written last; no audio I/O in process().
    void write(const std::filesystem::path& directory,
               const std::vector<std::string>& bus_ids) const
    {
        require_stopped();
        if (bus_ids.size() != widths_.size())
            throw std::invalid_argument("Capture bus metadata mismatch");
        const auto binary = directory / "samples.f32le";
        const auto metadata = directory / "capture.json";
        if (!std::filesystem::create_directory(directory))
            throw std::runtime_error("Capture directory already exists");
        try {
            std::ofstream data(binary, std::ios::binary);
            if (!data) throw std::runtime_error("Cannot open capture samples");
            std::array<char, 4096> bytes{};
            std::size_t used = 0;
            for (const auto& sample : samples()) {
                std::uint32_t bits;
                std::memcpy(&bits, &sample, sizeof(bits));
                for (unsigned shift = 0; shift < 32; shift += 8)
                    bytes[used++] = static_cast<char>((bits >> shift) & 0xff);
                if (used == bytes.size()) {
                    data.write(bytes.data(), static_cast<std::streamsize>(used));
                    used = 0;
                }
            }
            data.write(bytes.data(), static_cast<std::streamsize>(used));
            data.close();
            if (!data) throw std::runtime_error("Cannot write capture samples");

            auto json = app::service::json_stream();
            const auto end = host_.stopped_frame_position();
            json << "{\"format\":\"grafite.diagnostic.capture\","
                    "\"version\":1,\"encoding\":\"float32-le\","
                    "\"layout\":\"frame-interleaved\","
                    "\"sample_rate\":" << host_.spec().sample_rate
                 << ",\"first_frame\":0,\"capacity_frames\":" << capacity_
                 << ",\"captured_frames\":" << captured_
                 << ",\"processed_frames\":" << end
                 << ",\"truncated\":" << (end > capacity_)
                 << ",\"invalid_blocks\":" << invalid_blocks_
                 << ",\"buses\":[";
            for (std::size_t i = 0; i < widths_.size(); ++i) {
                if (i) json << ',';
                json << "{\"id\":";
                app::service::json_string(json, bus_ids[i]);
                json << ",\"channels\":" << widths_[i] << '}';
            }
            json << "]}\n";
            std::ofstream info(metadata, std::ios::binary);
            info << json.str();
            info.close();
            if (!info) throw std::runtime_error("Cannot write capture metadata");
        } catch (...) {
            std::error_code ec;
            std::filesystem::remove(metadata, ec);
            std::filesystem::remove(binary, ec);
            std::filesystem::remove(directory, ec);
            throw;
        }
    }

private:
    void require_stopped() const { (void)host_.stopped_frame_position(); }

    runtime::RuntimeHost& host_;
    io::AudioProcessor& inner_;
    const std::vector<ChannelCount> widths_;
    const FrameCount capacity_;
    std::size_t channels_ = 0;
    std::vector<Sample> samples_;
    FrameCount captured_ = 0;
    std::uint64_t invalid_blocks_ = 0;
};

} // namespace grafite::daemon
