// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "../common/service/host_config.hpp"
#include "grafite/io/channel_routing.hpp"

namespace grafite::daemon {

using OutputMap = std::array<ChannelCount, 2>;

inline OutputMap parse_output_map(const std::string& value)
{
    const auto comma = value.find(',');
    if (comma == std::string::npos)
        throw std::invalid_argument("Expected --output-map=LEFT,RIGHT");
    using app::service::number;
    return {number(value.substr(0, comma), 0, 31),
            number(value.substr(comma + 1), 0, 31)};
}

inline OutputMap host_output_map(const app::service::host_config::Json& value)
{
    namespace hc = app::service::host_config;
    const auto& items = hc::as<hc::Json::Array>(value, "output map array");
    if (items.size() != 2)
        throw std::invalid_argument("Expected two output map indices");
    return {hc::size(items[0], 0, 31), hc::size(items[1], 0, 31)};
}

/// Native playback currently exposes one stereo device bus. Preserve
/// the direct stereo path unless an explicit channel map was supplied.
inline std::optional<io::ChannelRouting> native_output_mapping(
    const std::vector<ChannelCount>& inputs,
    const std::vector<ChannelCount>& outputs,
    const std::optional<OutputMap>& map)
{
    if (!inputs.empty() || outputs.size() != 1)
        throw std::invalid_argument(
            "Native playback requires no input buses and one output bus");
    if (!map) {
        if (outputs[0] != 2)
            throw std::invalid_argument(
                "Non-stereo logical output requires --output-map=LEFT,RIGHT");
        return std::nullopt;
    }
    io::ChannelRouting routing({(*map)[0], (*map)[1]});
    routing.validate(outputs[0]);
    return routing;
}

} // namespace grafite::daemon
