#include "graph/plf.hpp"

#include <cassert>
#include <cmath>
#include <iostream>

using namespace catchup;

namespace {

bool approx_eq(double a, double b, double tol = 1e-6) {
    return std::abs(a - b) <= tol;
}

} // namespace

int main() {
    // 1. Constant profile
    auto c = TravelTimeProfile::constant(120.0);
    assert(c.complexity() == 1);
    assert(c.is_constant());
    assert(approx_eq(c.min_travel_time(), 120.0));
    assert(approx_eq(c.max_travel_time(), 120.0));
    assert(approx_eq(c.evaluate(0.0), 120.0));
    assert(approx_eq(c.evaluate(43200.0), 120.0));
    assert(approx_eq(c.evaluate(-100.0), 120.0));

    // 2. Piecewise linear profile over 24h (86400s)
    TravelTimeProfile p({
        {28800.0, 300.0}, // 08:00 -> 300s
        {0.0, 100.0},     // 00:00 -> 100s (intentionally unsorted input)
        {64800.0, 200.0}, // 18:00 -> 200s
    });

    assert(p.complexity() == 3);
    assert(!p.is_constant());
    assert(approx_eq(p.min_travel_time(), 100.0));
    assert(approx_eq(p.max_travel_time(), 300.0));

    // Exact breakpoints
    assert(approx_eq(p.evaluate(0.0), 100.0));
    assert(approx_eq(p.evaluate(28800.0), 300.0));
    assert(approx_eq(p.evaluate(64800.0), 200.0));

    // Midpoint [00:00, 08:00] -> 04:00 (14400s) => 200.0s
    assert(approx_eq(p.evaluate(14400.0), 200.0));

    // Periodic wrap-around: [18:00 (64800), 24:00 (86400)] spans 21600s from 200 -> 100
    // At 21:00 (75600s), halfway between 64800 and 86400 => 150.0s
    assert(approx_eq(p.evaluate(75600.0), 150.0));
    // Next day 04:00 (86400 + 14400) => 200.0s
    assert(approx_eq(p.evaluate(86400.0 + 14400.0), 200.0));
    // Negative time -10800s (21:00 previous day) => 150.0s
    assert(approx_eq(p.evaluate(-10800.0), 150.0));

    std::cout << "test_plf_eval passed!\n";
    return 0;
}
