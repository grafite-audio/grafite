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

#include <array>
#include <stdexcept>
#include <utility>
#include <vector>

#include "grafite/core/domain_connections.hpp"
#include "grafite/core/graph.hpp"

namespace {

using namespace grafite;

struct Ports {
    Graph graph;
    GraphAudioInputId input;
    GraphAudioInputId second_input;
    GraphAudioOutputId output;
    GraphAudioOutputId second_output;

    explicit Ports(ChannelCount channels)
        : input(graph.add_audio_input("In", channels)),
          second_input(graph.add_audio_input("In2", channels)),
          output(graph.add_audio_output("Out", channels)),
          second_output(graph.add_audio_output("Out2", channels))
    {
    }
};

template <typename F>
void expect_invalid(F&& operation)
{
    bool rejected = false;
    try {
        operation();
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    GRAFITE_CHECK(rejected);
}

void test_connection_validation()
{
    const ProcessSpec spec{48000.0, 64, 128};
    Ports a(1);
    Ports b(1);
    Ports c(1);
    Ports stereo(2);

    std::vector<CompiledGraph> additional;
    additional.push_back(std::move(b.graph).compile(spec));
    additional.push_back(std::move(c.graph).compile(spec));
    additional.push_back(std::move(stereo.graph).compile(spec));
    ExecutionDomain domain(
        std::move(a.graph).compile(spec), std::move(additional)
    );
    const auto& inspected = domain;

    GRAFITE_CHECK(a.input.value == b.input.value);
    GRAFITE_CHECK(a.output.value == b.output.value);
    GRAFITE_CHECK(a.input.value != a.output.value);
    GRAFITE_CHECK(inspected.graph({1}).audio_ports().size() == 4);

    const DomainAudioConnection ab{{{1}, a.output}, {{2}, b.input}};
    const DomainAudioConnection ac{{{1}, a.output}, {{3}, c.input}};
    const DomainAudioConnection bc{{{2}, b.output},
                                   {{3}, c.second_input}};
    const DomainAudioConnection ba{{{2}, b.output}, {{1}, a.input}};
    const DomainAudioConnection ca{{{3}, c.output}, {{1}, a.input}};

    validate_domain_audio_connections(inspected, {});
    validate_domain_audio_connections(inspected, std::array{ab});
    validate_domain_audio_connections(inspected, std::array{ab, ac, bc});
    // Registration order does not constrain a proposed dependency.
    validate_domain_audio_connections(inspected, std::array{ba});

    // Local checks intentionally do not detect cycles. A future plan
    // compiler must reject this set before it can become executable.
    validate_domain_audio_connections(inspected, std::array{ab, ba});

    auto input = domain.qualified_audio_input_buffer(ab.destination);
    input(0, 0) = 0.75F;
    domain.process(1);
    GRAFITE_CHECK(domain.frame_position() == 1);
    validate_domain_audio_connections(inspected, std::array{ab, ac});
    GRAFITE_CHECK(domain.frame_position() == 1);
    GRAFITE_CHECK(input(0, 0) == 0.75F);
    domain.process(1);
    GRAFITE_CHECK(input(0, 0) == 0.75F); // No transfer was activated.

    const auto reject = [&](DomainAudioConnection connection) {
        expect_invalid([&] {
            validate_domain_audio_connections(
                inspected, std::array{connection}
            );
        });
    };

    auto invalid = ab;
    invalid.source.graph = {0};
    reject(invalid);
    invalid = ab;
    invalid.destination.graph = {5};
    reject(invalid);
    invalid = ab;
    invalid.source.port = {0};
    reject(invalid);
    invalid = ab;
    invalid.destination.port = {0};
    reject(invalid);
    invalid = ab;
    invalid.source.port = {a.input.value};
    reject(invalid);
    invalid = ab;
    invalid.destination.port = {b.output.value};
    reject(invalid);

    reject({{{1}, a.output}, {{1}, a.input}});
    reject({{{1}, a.output}, {{4}, stereo.input}});
    reject({{{4}, stereo.output}, {{1}, a.input}});

    expect_invalid([&] {
        validate_domain_audio_connections(inspected, std::array{ab, ab});
    });
    // Distinct sources may target the same input, even from one graph.
    const DomainAudioConnection ba2{
        {{2}, b.second_output}, {{1}, a.input}
    };
    validate_domain_audio_connections(inspected, std::array{ba, ca, ba2});
    expect_invalid([&] {
        validate_domain_audio_connections(
            inspected, std::array{ba, ca, ba2, ba}
        );
    });
    const DomainAudioConnection incompatible{
        {{4}, stereo.output}, {{1}, a.input}
    };
    expect_invalid([&] {
        validate_domain_audio_connections(
            inspected, std::array{ba, incompatible}
        );
    });

    // Rejection does not store a partial set or affect later validation.
    validate_domain_audio_connections(inspected, std::array{ab, ac, bc});
    GRAFITE_CHECK(domain.frame_position() == 2);
    GRAFITE_CHECK(input(0, 0) == 0.75F);
}

}  // namespace

int main()
{
    test_connection_validation();
    return 0;
}
