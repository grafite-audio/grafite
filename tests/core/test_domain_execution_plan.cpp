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
#include <cstdint>
#include <initializer_list>
#include <stdexcept>
#include <utility>
#include <vector>

#include "grafite/core/domain_execution_plan.hpp"
#include "grafite/core/graph.hpp"

namespace {

using namespace grafite;

class TrackingNode final : public Node {
public:
    void process(const ProcessContext&) noexcept override
    {
        ++calls;
    }

    unsigned calls = 0;
};

struct Ports {
    Graph graph;
    GraphAudioInputId input;
    GraphAudioInputId second_input;
    GraphAudioOutputId output;
    TrackingNode* node;

    Ports()
        : input(graph.add_audio_input("In", 1)),
          second_input(graph.add_audio_input("In2", 1)),
          output(graph.add_audio_output("Out", 1)),
          node(&graph.add_node<TrackingNode>())
    {
    }
};

struct Fixture {
    std::array<Ports, 5> members;
    ExecutionDomain domain;

    Fixture()
        : domain(make_domain(members))
    {
    }

    static ExecutionDomain make_domain(std::array<Ports, 5>& members)
    {
        const ProcessSpec spec{48000.0, 64, 128};
        std::vector<CompiledGraph> additional;
        for (std::size_t i = 1; i < members.size(); ++i) {
            additional.push_back(
                std::move(members[i].graph).compile(spec)
            );
        }
        return ExecutionDomain(
            std::move(members[0].graph).compile(spec),
            std::move(additional)
        );
    }

    DomainAudioConnection edge(
        std::uint64_t source,
        std::uint64_t destination,
        bool second = false
    ) const
    {
        const auto& from = members[source - 1];
        const auto& to = members[destination - 1];
        return {
            {{source}, from.output},
            {{destination}, second ? to.second_input : to.input}
        };
    }
};

void expect_order(
    const std::vector<DomainGraphId>& order,
    std::initializer_list<std::uint64_t> expected
)
{
    GRAFITE_CHECK(order.size() == expected.size());
    std::size_t index = 0;
    for (const auto id : expected) {
        GRAFITE_CHECK(order[index++].value == id);
    }
}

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

void test_empty_and_independent()
{
    Graph graph;
    ExecutionDomain single(
        std::move(graph).compile({48000.0, 64, 128})
    );
    expect_order(compile_domain_execution_order(single, {}), {1});

    Fixture f;
    expect_order(
        compile_domain_execution_order(f.domain, {}), {1, 2, 3, 4, 5}
    );
}

void test_reverse_chain()
{
    Fixture f;
    const auto connections = std::array{
        f.edge(2, 1), f.edge(3, 2), f.edge(4, 3), f.edge(5, 4)
    };
    expect_order(
        compile_domain_execution_order(f.domain, connections),
        {5, 4, 3, 2, 1}
    );
}

void test_diamond_and_isolated_graph()
{
    Fixture f;
    const auto a = f.edge(4, 2);
    const auto b = f.edge(4, 3);
    const auto c = f.edge(2, 1);
    const auto d = f.edge(3, 1);

    expect_order(
        compile_domain_execution_order(f.domain, std::array{a, b, c, d}),
        {4, 2, 3, 1, 5}
    );
    expect_order(
        compile_domain_execution_order(f.domain, std::array{d, b, c, a}),
        {4, 2, 3, 1, 5}
    );
}

void test_parallel_edges()
{
    Fixture f;
    const auto connections = std::array{
        f.edge(3, 1), f.edge(3, 1, true), f.edge(1, 2)
    };
    expect_order(
        compile_domain_execution_order(f.domain, connections),
        {3, 1, 2, 4, 5}
    );
}

void test_fan_in_cycle()
{
    Fixture f;
    expect_invalid([&] {
        (void)compile_domain_execution_order(
            f.domain,
            std::array{f.edge(2, 1), f.edge(3, 1), f.edge(1, 2)}
        );
    });
}

void test_rejection_and_no_side_effects()
{
    Fixture f;
    const auto connection = f.edge(3, 1);
    auto input = f.domain.qualified_audio_input_buffer(
        connection.destination
    );
    input(0, 0) = 0.75F;
    f.domain.process(4);

    expect_invalid([&] {
        (void)compile_domain_execution_order(
            f.domain, std::array{f.edge(1, 2), f.edge(2, 1)}
        );
    });
    expect_invalid([&] {
        (void)compile_domain_execution_order(
            f.domain,
            std::array{f.edge(1, 2), f.edge(2, 3), f.edge(3, 1)}
        );
    });
    expect_invalid([&] {
        (void)compile_domain_execution_order(
            f.domain, std::array{connection, connection}
        );
    });
    auto invalid = connection;
    invalid.destination.graph = {0};
    expect_invalid([&] {
        (void)compile_domain_execution_order(f.domain, std::array{invalid});
    });

    expect_order(
        compile_domain_execution_order(f.domain, std::array{connection}),
        {2, 3, 1, 4, 5}
    );
    GRAFITE_CHECK(f.domain.frame_position() == 4);
    GRAFITE_CHECK(input(0, 0) == 0.75F);
    for (std::size_t i = 0; i < f.members.size(); ++i) {
        const DomainGraphId id{static_cast<std::uint64_t>(i) + 1};
        GRAFITE_CHECK(&f.domain.graph(id).node(0) == f.members[i].node);
        GRAFITE_CHECK(f.members[i].node->calls == 1);
    }
    f.domain.process(1);
    GRAFITE_CHECK(f.domain.frame_position() == 5);
    GRAFITE_CHECK(input(0, 0) == 0.75F);
}

}  // namespace

int main()
{
    test_empty_and_independent();
    test_reverse_chain();
    test_diamond_and_isolated_graph();
    test_parallel_edges();
    test_fan_in_cycle();
    test_rejection_and_no_side_effects();
    return 0;
}
