#include "graph/plf.hpp"

#include <cassert>
#include <cmath>
#include <iostream>
#include <vector>

using namespace catchup;

namespace {

bool approx_eq(double a, double b, double tol = 1e-5) {
    return std::abs(a - b) <= tol;
}

} // namespace

int main() {
    // 1. Constant profile inversion
    auto c = TravelTimeProfile::constant(150.0);
    assert(approx_eq(c.departure_for_arrival(1000.0), 850.0));
    assert(approx_eq(c.departure_for_arrival(50.0), -100.0));

    // 2. Time-dependent FIFO profile inversion across [-P, 2P]
    TravelTimeProfile f({
        {0.0, 100.0},
        {25200.0, 120.0},
        {28800.0, 360.0},
        {36000.0, 140.0},
        {61200.0, 300.0},
        {72000.0, 110.0},
    });
    assert(f.is_fifo());

    for (Timestamp tau = -DEFAULT_PERIOD; tau <= 2.0 * DEFAULT_PERIOD; tau += 137.0) {
        const Timestamp arr = tau + f.evaluate(tau);
        const Timestamp dep = f.departure_for_arrival(arr);
        assert(approx_eq(dep, tau));
        assert(approx_eq(dep + f.evaluate(dep), arr));
    }

    // 3. Multi-arc reverse path evaluation (simulating Algorithm 6: Combine)
    TravelTimeProfile g({
        {0.0, 200.0},
        {28000.0, 500.0},
        {36000.0, 210.0},
        {64800.0, 400.0},
    });
    assert(g.is_fifo());

    const std::vector<TravelTimeProfile> path = {f, g};
    for (Timestamp start = 0.0; start < DEFAULT_PERIOD; start += 600.0) {
        // Forward traversal
        Timestamp t = start;
        for (const auto& arc : path) {
            t += arc.evaluate(t);
        }
        // Reverse evaluation in reverse arc order
        Timestamp rev = t;
        for (auto it = path.rbegin(); it != path.rend(); ++it) {
            rev = it->departure_for_arrival(rev);
        }
        assert(approx_eq(rev, start));
    }

    std::cout << "test_plf_inverse passed!\n";
    return 0;
}
