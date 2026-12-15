#include "cch/cch_ops.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
#include <vector>

using namespace catchup;

namespace {

bool approx_eq(double a, double b, double tol = 1e-6) {
    return std::abs(a - b) <= tol;
}

} // namespace

int main() {
    TimeDependentGraph g(4);
    TravelTimeProfile p10({{0.0, 100.0}, {43200.0, 200.0}});
    TravelTimeProfile p02({{0.0, 150.0}, {43200.0, 50.0}});
    TravelTimeProfile p23({{0.0, 80.0}, {43200.0, 120.0}});
    TravelTimeProfile p13_direct({{0.0, 400.0}, {43200.0, 300.0}});

    g.add_arc(1, 0, p10, true);
    g.add_arc(0, 2, p02, true);
    g.add_arc(2, 3, p23, true);
    ArcId a13 = g.add_arc(1, 3, p13_direct, true);

    CCHGraph cch = CCHGraph::build(g, {0, 1, 2, 3});

    ArcId cch_10 = cch.find_arc(1, 0);
    ArcId cch_02 = cch.find_arc(0, 2);
    ArcId cch_12 = cch.find_arc(1, 2);
    ArcId cch_23 = cch.find_arc(2, 3);
    ArcId cch_13 = cch.find_arc(1, 3);

    cch.arc(cch_12).expansions.push_back(Expansion::make_triangle(cch_10, cch_02, 0.0));

    // Exact expected profile for 1 -> 3: min(p13_direct, p23 o (p02 o p10))
    TravelTimeProfile path_102 = TravelTimeProfile::link(p02, p10);
    TravelTimeProfile path_1023 = TravelTimeProfile::link(p23, path_102);
    auto exact_merge = TravelTimeProfile::merge(p13_direct, path_1023);

    // Populate cch_13 expansions from the exact dominance intervals
    for (const auto& iv : exact_merge.intervals) {
        if (iv.take_second) {
            cch.arc(cch_13).expansions.push_back(
                Expansion::make_triangle(cch_12, cch_23, iv.start));
        } else {
            cch.arc(cch_13).expansions.push_back(
                Expansion::make_original(a13, iv.start));
        }
    }

    ProfileCache cache;
    const TravelTimeProfile& rec = cch_reconstruct_profile(cch, g, cch_13, cache);
    assert(!rec.empty());
    assert(cache.count(cch_13) == 1);

    // Sub-interval reconstruction matches full reconstruction on [20000, 60000]
    ProfileCache iv_cache;
    auto iv_pts = cch_reconstruct_interval(cch, g, cch_13, 20000.0, 60000.0, iv_cache);
    assert(!iv_pts.empty());
    assert(approx_eq(iv_pts.front().departure_time, 20000.0));
    assert(approx_eq(iv_pts.back().departure_time, 60000.0));
    auto eval_seg = [](const std::vector<Breakpoint>& seg, Timestamp tau) -> Duration {
        if (tau <= seg.front().departure_time + EPS) return seg.front().travel_time;
        if (tau >= seg.back().departure_time - EPS) return seg.back().travel_time;
        for (size_t i = 0; i + 1 < seg.size(); ++i) {
            if (tau <= seg[i + 1].departure_time + EPS) {
                const double denom = seg[i + 1].departure_time - seg[i].departure_time;
                const double alpha = (denom > EPS) ? ((tau - seg[i].departure_time) / denom) : 0.0;
                return seg[i].travel_time + alpha * (seg[i + 1].travel_time - seg[i].travel_time);
            }
        }
        return seg.back().travel_time;
    };
    for (int t = 20000; t <= 60000; t += 500) {
        Timestamp tau = static_cast<Timestamp>(t);
        assert(approx_eq(eval_seg(iv_pts, tau), exact_merge.merged.evaluate(tau)));
    }

    // Verify point-by-point agreement with both exact_merge and cch_eval across 24 hours
    for (int t = 0; t < 86400; t += 60) {
        Timestamp tau = static_cast<Timestamp>(t);
        Duration d_rec = rec.evaluate(tau);
        Duration d_exact = exact_merge.merged.evaluate(tau);
        Duration d_eval = cch_eval(cch, g, cch_13, tau);
        assert(approx_eq(d_rec, d_exact));
        assert(approx_eq(d_rec, d_eval));
    }

    // Convenience overload without external cache
    TravelTimeProfile rec2 = cch_reconstruct_profile(cch, g, cch_13);
    assert(approx_eq(rec2.evaluate(43200.0), exact_merge.merged.evaluate(43200.0)));

    // Irrelevant arc returns empty profile
    ArcId cch_31 = cch.find_arc(3, 1);
    TravelTimeProfile rec_bad = cch_reconstruct_profile(cch, g, cch_31);
    assert(rec_bad.empty());

    std::cout << "test_cch_reconstruct passed! (|reconstructed|=" << rec.complexity() << ")\n";
    return 0;
}
