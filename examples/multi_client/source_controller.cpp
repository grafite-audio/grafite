// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include <grafite/client/client.hpp>

#include "clock_observation.hpp"

#include <algorithm>
#include <cmath>
#include <chrono>
#include <iostream>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>

namespace {
using namespace grafite::client;

void require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

std::uint64_t anchor(const Client& client)
{
    return multi_client::observe_anchor([&] {
        const auto s = client.status();
        const auto& c = client.capabilities();
        require(s.generation == c.generation && s.clock_epoch == c.clock_epoch &&
                s.backend == "null" && s.graph_count == 2 &&
                s.sample_rate == c.sample_rate && s.max_block == c.max_block &&
                !s.host_mute.requested_muted && !s.host_mute.completed_muted &&
                !s.host_mute.pending, "unexpected daemon status");
        return s.clock_anchor_frame;
    }, [] { std::this_thread::sleep_for(std::chrono::milliseconds(2)); });
}

void run()
{
    const auto instances = discover();
    require(instances.size() == 1, "expected exactly one daemon");
    const auto& instance = instances.front();
    auto client = Client::connect_local(instance.port, instance.instance);
    const auto& caps = client.capabilities();
    require(client.session().id == "multi_client", "wrong session");
    require(caps.sample_rate == 48000 && caps.max_block == 512 &&
            caps.horizon_frames / 2 > caps.lead_frames &&
            caps.horizon_frames - caps.horizon_frames / 2 >= 600,
            "unexpected timing capabilities");
    const auto graphs = client.graphs();
    require(graphs.total == 2 && !graphs.next_offset &&
            std::any_of(graphs.items.begin(), graphs.items.end(),
                [](const auto& g) { return g.id == "source"; }), "source graph");
    const auto queues = client.queues();
    require(!queues.next_offset &&
            std::any_of(queues.items.begin(), queues.items.end(),
                [](const auto& q) {
                    return q.id == "source_control" && q.graph == "source" &&
                           q.input == "parameters" && q.parameter &&
                           q.kind == "parameter" && q.source == "service";
                }), "source queue");
    const auto parameters = client.parameters("source");
    require(!parameters.next_offset && parameters.items.size() == 1,
            "source parameter count");
    const auto& gain = parameters.items.front();
    require(gain.input == "parameters" && gain.key == "gain" && gain.writable &&
            gain.minimum == 0 && gain.maximum == 4 && gain.requested == 0.25,
            "source gain contract");

    (void)anchor(client);
    auto stream = client.open_stream();
    const auto id = stream.stream_id();
    std::cout << "ready " << caps.generation << ' ' << id << ' '
              << instance.pid << ' ' << instance.port << ' ' << caps.clock_epoch
              << ' ' << caps.sample_rate << ' ' << caps.max_block << std::endl;
    std::uint64_t sequence = 0;
    for (std::string line; std::getline(std::cin, line);) {
        if (line == "close") {
            stream.close();
            std::cout << "closed" << std::endl;
            return;
        }
        if (line == "status") {
            std::cout << "frame " << anchor(client) << std::endl;
            continue;
        }
        std::istringstream input(line);
        input.imbue(std::locale::classic());
        std::string command, extra;
        double value = 0;
        require(bool(input >> command >> value) && command == "set" &&
                !(input >> extra) && std::isfinite(value) &&
                value >= gain.minimum && value <= gain.maximum,
                "expected set VALUE, status or close");
        const auto now = anchor(client);
        const auto margin = caps.horizon_frames / 2;
        // Choose a nonzero (peak) sine sample so a one-frame control
        // error at the transition cannot hide at a zero crossing.
        constexpr std::uint64_t period = 600, peak = 150;
        require(now <= std::numeric_limits<std::uint64_t>::max() - margin - period,
                "schedule overflow");
        const auto earliest = now + margin;
        const auto frame = earliest + (peak + period - earliest % period) % period;
        const auto receipt = stream.submit(Parameter{
            "source", "parameters", "gain", value, client.at_frame(frame)});
        if (const auto* rejected = std::get_if<Rejected>(&receipt.outcome))
            throw std::runtime_error("source rejected: " + rejected->error);
        if (const auto* uncertain = std::get_if<Indeterminate>(&receipt.outcome))
            throw std::runtime_error("source indeterminate: " + uncertain->error);
        const auto* queued = std::get_if<Queued>(&receipt.outcome);
        require(queued && !receipt.replayed && receipt.generation == caps.generation &&
                receipt.stream_id == id && receipt.sequence == ++sequence &&
                queued->clock_epoch == caps.clock_epoch &&
                queued->scheduled_frame == frame && !queued->adjustment_frames,
                "unexpected source receipt");
        std::cout << "queued " << receipt.generation << ' ' << receipt.stream_id
                  << ' ' << receipt.sequence << ' ' << queued->clock_epoch
                  << ' ' << queued->scheduled_frame << std::endl;
    }
    throw std::runtime_error("source input closed without explicit stream close");
}
} // namespace

int main()
{
    try {
        std::cout.imbue(std::locale::classic());
        run();
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "source_controller: " << e.what() << '\n';
        return 1;
    }
}
