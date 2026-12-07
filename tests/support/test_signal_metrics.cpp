// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "check.hpp"
#include "signal_metrics.hpp"

#include <array>
#include <limits>

using namespace grafite;
using namespace grafite::test;

int main()
{
    const std::array<Sample, 4> a{-1, 0, 1, 2};
    const std::array<Sample, 4> b{0, 0, 0, 0};
    const auto m = signal_metrics(a);
    GRAFITE_CHECK(m.finite == 4 && m.nonfinite == 0);
    GRAFITE_CHECK_NEAR(m.peak, 2, 0);
    GRAFITE_CHECK_NEAR(m.dc, 0.5, 0);
    GRAFITE_CHECK_NEAR(m.rms, std::sqrt(1.5), 1e-12);

    const auto e = error_metrics(a, b);
    GRAFITE_CHECK(e.finite_pairs == 4 && e.nonfinite_pairs == 0);
    GRAFITE_CHECK_NEAR(e.max_absolute, 2, 0);
    GRAFITE_CHECK_NEAR(e.rms, std::sqrt(1.5), 1e-12);

    const auto inf = std::numeric_limits<Sample>::infinity();
    const auto nan = std::numeric_limits<Sample>::quiet_NaN();
    const std::array<Sample, 4> invalid{nan, 2, -inf, inf};
    const auto mi = signal_metrics(invalid);
    GRAFITE_CHECK(mi.finite == 1 && mi.nonfinite == 3);
    GRAFITE_CHECK(mi.peak == 2 && mi.dc == 2 && mi.rms == 2);
    const auto ei = error_metrics(a, invalid);
    GRAFITE_CHECK(ei.finite_pairs == 1 && ei.nonfinite_pairs == 3);
    GRAFITE_CHECK(ei.max_absolute == 2 && ei.rms == 2);
    const auto reverse = error_metrics(invalid, a);
    GRAFITE_CHECK(reverse.nonfinite_pairs == 3);
    const auto empty = signal_metrics({});
    GRAFITE_CHECK(empty.finite == 0 && empty.nonfinite == 0);
    GRAFITE_CHECK(empty.peak == 0 && empty.dc == 0 && empty.rms == 0);
    const std::array<Sample, 1> all_invalid{nan};
    GRAFITE_CHECK(signal_metrics(all_invalid).finite == 0);
    GRAFITE_CHECK(error_metrics({}, {}).finite_pairs == 0);
    bool rejected = false;
    try {
        (void)error_metrics(a, {});
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    GRAFITE_CHECK(rejected);
}
