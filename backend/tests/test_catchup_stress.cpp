#include "algorithms/cch_ea.hpp"
#include "algorithms/cch_profile.hpp"
#include "algorithms/td_dijkstra.hpp"
#include "algorithms/td_profile_dijkstra.hpp"
#include "api/routing_engine.hpp"
#include "utils/network_loader.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
#include <random>

using namespace catchup;

namespace {

void verify_engine(RoutingEngine& engine, std::mt19937& rng, int ea_trials, int prof_trials) {
    const std::size_t n = engine.graph().num_nodes();
    std::uniform_int_distribution<NodeId> node_dist(0, static_cast<NodeId>(n - 1));
    std::uniform_real_distribution<Timestamp> dep_dist(0.0, DEFAULT_PERIOD - 1.0);

    for (int i = 0; i < ea_trials; ++i) {
        NodeId s = node_dist(rng);
        NodeId t = node_dist(rng);
        Timestamp tau = dep_dist(rng);

        auto ea = engine.query_ea(s, t, tau);
        auto base = engine.query_dijkstra_baseline(s, t, tau);
        assert(ea.found == base.found);
        if (ea.found) {
            assert(std::abs(ea.travel_time - base.travel_time) <= 1e-4);
            assert(std::abs(engine.graph().eval_path(ea.path, tau) - ea.travel_time) <= 1e-4);
        }
    }

    TDProfileDijkstra oracle(engine.graph());
    for (int i = 0; i < prof_trials; ++i) {
        NodeId s = node_dist(rng);
        NodeId t = node_dist(rng);

        auto prof = engine.query_profile(s, t);
        auto ora = oracle.query(s, t);
        assert(prof.found == ora.found);
        if (prof.found) {
            for (int dep = 0; dep < 86400; dep += 600) {
                Timestamp tau = static_cast<Timestamp>(dep);
                assert(std::abs(prof.travel_time_profile.evaluate(tau) -
                                ora.travel_time_profile.evaluate(tau)) <= 1e-4);
            }
        }
    }
}

} // namespace

int main() {
    std::mt19937 rng(98765);

    // 1. Exact mode on 12x12 city grid (144 nodes)
    TimeDependentGraph city_exact = generate_city_grid(12, 12);
    RoutingEngine engine_exact(std::move(city_exact), DEFAULT_APPROX_THRESHOLD_BETA, 1.0);
    verify_engine(engine_exact, rng, 30, 5);

    // 2. Live traffic updates (3 arcs scaled) + re-verification
    std::uniform_int_distribution<ArcId> arc_dist(
        0, static_cast<ArcId>(engine_exact.graph().num_arcs() - 1));
    for (int k = 0; k < 3; ++k) {
        engine_exact.apply_congestion_multiplier(arc_dist(rng), 2.5);
    }
    verify_engine(engine_exact, rng, 15, 3);

    // 3. Aggressive bound approximation (beta = 8, epsilon = 1.0) on 8x8 city grid
    TimeDependentGraph city_approx = generate_city_grid(8, 8);
    RoutingEngine engine_approx(std::move(city_approx), /*beta=*/8, /*epsilon=*/1.0);
    verify_engine(engine_approx, rng, 20, 4);

    std::cout << "test_catchup_stress passed! (exact + live-update + beta=8 approx)\n";
    return 0;
}
