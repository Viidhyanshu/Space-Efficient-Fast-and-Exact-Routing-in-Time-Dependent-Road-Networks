#include "graph/plf.hpp"

#include <cassert>
#include <cmath>
#include <iostream>

using namespace catchup;

namespace {

bool approx_eq(double a, double b, double tol = 1e-5) {
    return std::abs(a - b) <= tol;
}

void verify_link_exact(const TravelTimeProfile& g, const TravelTimeProfile& f) {
    assert(f.is_fifo());
    assert(g.is_fifo());

    TravelTimeProfile linked = TravelTimeProfile::link(g, f);
    assert(linked.is_fifo());

    // Verify exactness across the full 24h period (every 10s + all breakpoints)
    for (Timestamp tau = 0.0; tau < DEFAULT_PERIOD; tau += 10.0) {
        const Duration expected = f.evaluate(tau) + g.evaluate(tau + f.evaluate(tau));
        const Duration actual = linked.evaluate(tau);
        assert(approx_eq(actual, expected));
    }
    for (const auto& bp : f.breakpoints()) {
        const Duration expected =
            f.evaluate(bp.departure_time) +
            g.evaluate(bp.departure_time + f.evaluate(bp.departure_time));
        assert(approx_eq(linked.evaluate(bp.departure_time), expected));
    }
}

} // namespace

int main() {
    auto c = TravelTimeProfile::constant(150.0);

    TravelTimeProfile f({
        {0.0, 100.0},
        {25200.0, 120.0},
        {28800.0, 360.0}, // Morning peak
        {36000.0, 140.0},
        {61200.0, 300.0}, // Evening peak
        {72000.0, 110.0},
    });

    TravelTimeProfile g({
        {0.0, 200.0},
        {28000.0, 500.0},
        {32400.0, 220.0},
        {60000.0, 450.0},
        {68400.0, 180.0},
    });

    // 1. Constant o TD and TD o Constant
    verify_link_exact(c, f);
    verify_link_exact(g, c);

    // 2. General TD o TD (with intermediate breakpoints and wrap-around)
    verify_link_exact(g, f);
    verify_link_exact(f, g);

    // 3. Steep -1.0 slope (flat arrival segment)
    TravelTimeProfile flat_arr({
        {0.0, 300.0},
        {200.0, 100.0}, // arrival stays 300.0 on [0, 200]
        {1000.0, 250.0},
    });
    verify_link_exact(g, flat_arr);

    std::cout << "test_plf_link passed!\n";
    return 0;
}
