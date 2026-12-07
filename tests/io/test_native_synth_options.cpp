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

#include <initializer_list>
#include <string>
#include <vector>

#include "native_synth_common.hpp"

using namespace grafite::examples::native_synth;

Options parse(std::initializer_list<const char*> args, bool allow_output = false)
{
    std::vector<std::string> storage(args.begin(), args.end());
    std::vector<char*> argv;
    for (auto& arg : storage) argv.push_back(arg.data());
    return parse_options(static_cast<int>(argv.size()), argv.data(), 2, allow_output);
}

template <typename F>
void reject(F f)
{
    bool rejected = false;
    try { f(); } catch (const std::exception&) { rejected = true; }
    GRAFITE_CHECK(rejected);
}

int main()
{
    const auto mono = parse({"synth", "0"});
    GRAFITE_CHECK(mono.index == 0 && mono.seconds == 30 && mono.gain == 0.1);
    GRAFITE_CHECK(mono.channel == 1 && !mono.voices_seen && !mono.profile);
    GRAFITE_CHECK(mono.smoothing_seconds == 0.005);
    GRAFITE_CHECK(mono.steal_seconds == 0.003 && mono.overlap.reserve_voices == 0);
    GRAFITE_CHECK(!mono.state && !mono.cc_map && !mono.control_demo);
    const auto control = parse({"synth", "0", "--voices=2", "--cc-map", "--control-demo"});
    GRAFITE_CHECK(control.state && control.cc_map && control.control_demo);
    reject([] { parse({"synth", "0", "--cc-map"}); });
    reject([] { parse({"synth", "0", "--control-demo"}); });
    GRAFITE_CHECK(parse({"synth", "0", "--voices=2", "--state"}).state);
    reject([] { parse({"synth", "0", "--state"}); });
    const auto overlap = parse({"synth", "0", "--voices=16", "--reserve=4",
                                "--overlap-ms=10"});
    GRAFITE_CHECK(overlap.overlap.reserve_voices == 4 &&
           overlap.overlap.release_seconds == 0.010);
    reject([] { parse({"synth", "0", "--reserve=1"}); });
    reject([] { parse({"synth", "0", "--voices=2", "--reserve=33"}); });
    reject([] { parse({"synth", "0", "--voices=2", "--overlap-ms=3"}); });
    reject([] { parse({"synth", "0", "--voices=2", "--reserve=1", "--steal-ms=0"}); });
    const auto hard = parse({"synth", "0", "--voices=2", "--steal-ms=0"});
    GRAFITE_CHECK(hard.steal_seconds == 0);
    reject([] { parse({"synth", "0", "--steal-ms=3"}); });
    reject([] { parse({"synth", "0", "--voices=2", "--steal-ms=101"}); });
    const auto mix = parse({"synth", "0", "--voices=16", "--mix=sqrt", "--smooth-ms=0"});
    GRAFITE_CHECK(mix.mix == grafite::dsp::VoiceMix::root_capacity && mix.smoothing_seconds == 0);
    reject([] { parse({"synth", "0", "--mix=sqrt"}); });
    reject([] { parse({"synth", "0", "--smooth-ms=-1"}); });
    const auto poly = parse({"synth", "1", "30", "0.2", "16", "saw",
        "lp", "1200", "0.8", "--voices=16", "--mod=all", "--bend=12",
        "--profile", "--output=default"}, true);
    GRAFITE_CHECK(poly.voices_seen && poly.voices == 16 && poly.profile);
    GRAFITE_CHECK(poly.channel == 16 && poly.index == 1 && poly.gain == 0.2);
    GRAFITE_CHECK(poly.filter && poly.filter->cutoff == 1200 && poly.filter->q == 0.8);
    GRAFITE_CHECK(poly.bend_range == 12 && poly.output == "default");
    GRAFITE_CHECK(poly.modulation == grafite::examples::Modulation::all);
    reject([] { parse({"synth", "2"}); });
    reject([] { parse({"synth", "0", "--voices=0"}); });
    reject([] { parse({"synth", "0", "--voices=129"}); });
    reject([] { parse({"synth", "0", "--output=default"}); });
    reject([] { parse({"synth", "0", "--output="}, true); });
    reject([] { parse({"synth", "0", "30", "0.1", "0"}); });
}
