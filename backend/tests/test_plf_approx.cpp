#include "graph/plf.hpp"

#include <cassert>
#include <cmath>
#include <iostream>
#include <vector>

using namespace catchup;

int main() {
    // Build a 120-breakpoint oscillating PLF (simulating high-complexity shortcut)
    std::vector<Breakpoint> pts;
    for (int i = 0; i < 120; ++i) {
        const Timestamp t = static_cast<double>(i) * (DEFAULT_PERIOD / 120.0);
        const Duration tt = 200.0 + 40.0 * std::sin(2.0 * M_PI * t / DEFAULT_PERIOD) +
                            0.4 * std::sin(20.0 * M_PI * t / DEFAULT_PERIOD);
        pts.push_back(Breakpoint{t, tt});
    }

    TravelTimeProfile orig(pts);
    assert(orig.complexity() == 120);
    assert(orig.is_fifo());

    const Duration eps = 1.0;
    auto approx = orig.approximate_bounds(eps);

    // Complexity should be significantly reduced
    assert(approx.lower_bound.complexity() < orig.complexity());
    assert(approx.upper_bound.complexity() < orig.complexity());

    // Verify lb(tau) <= orig(tau) <= ub(tau) and tight spread across full 24h
    for (Timestamp tau = 0.0; tau < DEFAULT_PERIOD; tau += 10.0) {
        const Duration f_val = orig.evaluate(tau);
        const Duration lb_val = approx.lower_bound.evaluate(tau);
        const Duration ub_val = approx.upper_bound.evaluate(tau);
        assert(lb_val <= f_val + 1e-6);
        assert(f_val <= ub_val + 1e-6);
        assert(ub_val - lb_val <= eps + 1e-6);
    }

    for (const auto& bp : orig.breakpoints()) {
        const Duration f_val = bp.travel_time;
        const Duration lb_val = approx.lower_bound.evaluate(bp.departure_time);
        const Duration ub_val = approx.upper_bound.evaluate(bp.departure_time);
        assert(lb_val <= f_val + 1e-6);
        assert(f_val <= ub_val + 1e-6);
    }

    std::cout << "test_plf_approx passed! (orig=" << orig.complexity()
              << ", lb=" << approx.lower_bound.complexity()
              << ", ub=" << approx.upper_bound.complexity() << ")\n";
    return 0;
}
