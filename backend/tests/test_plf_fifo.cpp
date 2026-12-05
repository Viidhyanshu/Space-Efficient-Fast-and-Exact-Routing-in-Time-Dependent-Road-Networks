#include "graph/plf.hpp"

#include <cassert>
#include <iostream>

using namespace catchup;

int main() {
    // 1. Valid FIFO profile (including exact -1.0 slope)
    TravelTimeProfile valid({
        {0.0, 200.0},
        {100.0, 100.0}, // slope = -1.0 (arrival stays 200.0)
        {300.0, 150.0},
    });
    assert(valid.is_fifo());

    // 2. Interior FIFO violation: depart 100s later, travel time drops by 150s -> arrive 50s earlier
    TravelTimeProfile bad_interior({
        {0.0, 200.0},
        {100.0, 50.0},
        {500.0, 200.0},
    });
    assert(!bad_interior.is_fifo());

    auto fixed_interior = bad_interior.enforce_fifo();
    assert(fixed_interior.is_fifo());
    // Sample across entire period to verify monotonic arrival times
    Timestamp prev_arr = -1e18;
    for (Timestamp t = 0.0; t < DEFAULT_PERIOD; t += 50.0) {
        const Timestamp arr = t + fixed_interior.evaluate(t);
        assert(arr + EPS >= prev_arr);
        prev_arr = arr;
    }

    // 3. Wrap-around FIFO violation across midnight:
    // At 86000s (400s before midnight), travel time is 1000s (arrival = 87000s).
    // At 0s (midnight), travel time is 100s (arrival = 86500s < 87000s).
    TravelTimeProfile bad_wrap({
        {0.0, 100.0},
        {86000.0, 1000.0},
    });
    assert(!bad_wrap.is_fifo());

    auto fixed_wrap = bad_wrap.enforce_fifo();
    assert(fixed_wrap.is_fifo());
    assert(fixed_wrap.evaluate(0.0) >= 600.0 - EPS);

    // 4. Non-positive travel time rejected
    TravelTimeProfile non_pos({{0.0, 0.0}, {100.0, 50.0}});
    assert(!non_pos.is_fifo());

    std::cout << "test_plf_fifo passed!\n";
    return 0;
}
