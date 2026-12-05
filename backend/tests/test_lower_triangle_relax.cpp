#include "cch/cch_customization.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
#include <vector>

using namespace catchup;

namespace {

bool approx_eq(double a, double b, double tol = 1e-6) {
    return std::abs(a - b) <= tol;
}

TravelTimeProfile make_sinusoidal_profile(std::size_t num_points,
                                          Duration base,
                                          Duration amp,
                                          double phase = 0.0) {
    std::vector<Breakpoint> bps;
    bps.reserve(num_points);
    for (std::size_t i = 0; i < num_points; ++i) {
        Timestamp t = (DEFAULT_PERIOD * static_cast<double>(i)) / static_cast<double>(num_points);
        Duration d = base + amp * std::sin(2.0 * M_PI * t / DEFAULT_PERIOD + phase);
        bps.push_back({t, d});
    }
    return TravelTimeProfile(std::move(bps)).enforce_fifo();
}

} // namespace

int main() {
    // 1. Irrelevant input arcs return false
    ArcWorkingState empty_state;
    ArcWorkingState target;
    ArcWorkingState s1 = ArcWorkingState::from_original(TravelTimeProfile::constant(10.0));
    assert(!lower_triangle_relax(target, empty_state, s1));
    assert(!target.relevant);

    // 2. First-time initialization of irrelevant target
    ArcWorkingState s2 = ArcWorkingState::from_original(
        TravelTimeProfile({{0.0, 20.0}, {43200.0, 40.0}}));
    assert(lower_triangle_relax(target, s1, s2));
    assert(target.relevant);
    assert(target.exact);
    // Departure at 0 -> arrives at s2 at 10 -> s2(10) ~ 20 + 10/43200*20
    assert(approx_eq(target.lower.evaluate(0.0), 10.0 + s2.lower.evaluate(10.0)));

    // 3. Scalar bound pruning: tri_min > target.max_tt
    ArcWorkingState slow1 = ArcWorkingState::from_original(TravelTimeProfile::constant(50.0));
    ArcWorkingState slow2 = ArcWorkingState::from_original(TravelTimeProfile::constant(50.0));
    assert(!lower_triangle_relax(target, slow1, slow2));

    // 4. Exact merge when new triangle beats target on part of the day
    ArcWorkingState fast1 = ArcWorkingState::from_original(TravelTimeProfile::constant(15.0));
    ArcWorkingState fast2 = ArcWorkingState::from_original(
        TravelTimeProfile({{0.0, 30.0}, {43200.0, 10.0}}));
    assert(lower_triangle_relax(target, fast1, fast2));
    assert(target.exact);
    // At t = 0: old is ~30.0046, new is 15 + 30*(1 - 15/43200) ~ 45 -> old wins
    assert(approx_eq(target.lower.evaluate(0.0), 10.0 + s2.lower.evaluate(10.0)));
    // At t = 43200: old is 10 + s2(43210) ~ 50, new is 15 + 10 ~ 25 -> new wins
    assert(approx_eq(target.lower.evaluate(43200.0), 15.0 + fast2.lower.evaluate(43215.0)));

    // 5. Dominated triangle returns false
    ArcWorkingState dom1 = ArcWorkingState::from_original(TravelTimeProfile::constant(30.0));
    ArcWorkingState dom2 = ArcWorkingState::from_original(TravelTimeProfile::constant(30.0));
    assert(!lower_triangle_relax(target, dom1, dom2));

    // 6. Approximation bound invariant with small beta
    const std::size_t small_beta = 10;
    const Duration eps = 1.0;
    TravelTimeProfile p1 = make_sinusoidal_profile(60, 100.0, 30.0, 0.0);
    TravelTimeProfile p2 = make_sinusoidal_profile(60, 120.0, 40.0, 1.2);
    TravelTimeProfile p3 = make_sinusoidal_profile(60, 220.0, 50.0, 2.5);

    ArcWorkingState a1 = ArcWorkingState::from_original(p1, small_beta, eps);
    ArcWorkingState a2 = ArcWorkingState::from_original(p2, small_beta, eps);
    ArcWorkingState approx_target = ArcWorkingState::from_original(p3, small_beta, eps);
    assert(!a1.exact && !a2.exact && !approx_target.exact);

    assert(lower_triangle_relax(approx_target, a1, a2, small_beta, eps));
    assert(!approx_target.exact);
    TravelTimeProfile exact_merged =
        TravelTimeProfile::merge(p3, TravelTimeProfile::link(p2, p1)).merged;
    assert(approx_target.lower.complexity() < exact_merged.complexity());
    assert(approx_target.upper.complexity() < exact_merged.complexity());
    for (int t = 0; t < 86400; t += 300) {
        Timestamp tau = static_cast<Timestamp>(t);
        Duration exact_val = exact_merged.evaluate(tau);
        Duration lb = approx_target.lower.evaluate(tau);
        Duration ub = approx_target.upper.evaluate(tau);
        assert(lb <= exact_val + 1e-6);
        assert(exact_val <= ub + 1e-6);
    }

    std::cout << "test_lower_triangle_relax passed!\n";
    return 0;
}
