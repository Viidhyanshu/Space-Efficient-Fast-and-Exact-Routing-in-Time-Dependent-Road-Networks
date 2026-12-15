#include "cch/cch_ops.hpp"
#include <algorithm>
#include <cmath>

namespace catchup {

namespace {

Timestamp normalize_time(Timestamp tau, Timestamp period) {
    Timestamp m = std::fmod(tau, period);
    if (m < 0.0) m += period;
    if (m >= period) m -= period;
    return m;
}

const Expansion& find_expansion_at(const std::vector<Expansion>& expansions,
                                   Timestamp tau_mod) {
    auto it = std::upper_bound(
        expansions.begin(), expansions.end(), tau_mod + EPS,
        [](Timestamp t, const Expansion& e) { return t < e.start_time; });
    if (it == expansions.begin()) {
        return expansions.back();
    }
    return *(it - 1);
}

Duration unpack_rec(const CCHGraph& cch,
                    const TimeDependentGraph& graph,
                    ArcId arc_id,
                    Timestamp tau,
                    std::vector<ArcId>& out_orig_arcs) {
    if (arc_id == INVALID_ARC || arc_id >= cch.num_arcs()) {
        return INF_TIME;
    }

    const CCHArc& arc = cch.arc(arc_id);
    if (arc.expansions.empty()) {
        if (arc.orig_arc != INVALID_ARC) {
            out_orig_arcs.push_back(arc.orig_arc);
            return graph.arc(arc.orig_arc).profile.evaluate(tau);
        }
        return INF_TIME;
    }

    const Timestamp tau_mod = normalize_time(tau, DEFAULT_PERIOD);
    const Expansion& exp = find_expansion_at(arc.expansions, tau_mod);

    if (exp.is_original()) {
        out_orig_arcs.push_back(exp.first_arc);
        return graph.arc(exp.first_arc).profile.evaluate(tau);
    }

    if (exp.is_triangle()) {
        const Duration d1 = unpack_rec(cch, graph, exp.first_arc, tau, out_orig_arcs);
        if (d1 >= INF_TIME) return INF_TIME;
        const Duration d2 = unpack_rec(cch, graph, exp.second_arc, tau + d1, out_orig_arcs);
        if (d2 >= INF_TIME) return INF_TIME;
        return d1 + d2;
    }

    return INF_TIME;
}

std::vector<NodeId> build_node_path(const TimeDependentGraph& graph,
                                    const std::vector<ArcId>& orig_arcs) {
    std::vector<NodeId> path;
    if (orig_arcs.empty()) return path;
    path.reserve(orig_arcs.size() + 1);
    path.push_back(graph.arc(orig_arcs[0]).from);
    for (ArcId a : orig_arcs) {
        path.push_back(graph.arc(a).to);
    }
    return path;
}

// Dual-buffer merging (Fig. 4): alternates between two reusable breakpoint buffers
// when merging a sequence of segment profiles on [t_start, t_end].
std::vector<Breakpoint> merge_segments_dual_buffer(
    const std::vector<std::vector<Breakpoint>>& segments) {
    if (segments.empty()) return {};
    if (segments.size() == 1) return segments[0];

    std::vector<Breakpoint> buf_a = segments[0];
    std::vector<Breakpoint> buf_b;
    for (std::size_t i = 1; i < segments.size(); ++i) {
        TravelTimeProfile::merge_segments(buf_a, segments[i], buf_b);
        buf_a.swap(buf_b);
    }
    return buf_a;
}

void append_interval_piece(std::vector<Breakpoint>& dst,
                           const std::vector<Breakpoint>& piece) {
    for (const auto& bp : piece) {
        if (!dst.empty() && std::abs(dst.back().departure_time - bp.departure_time) <= EPS) {
            dst.back().travel_time = bp.travel_time;
        } else {
            dst.push_back(bp);
        }
    }
}

std::vector<Breakpoint> reconstruct_interval_single_period(
    const CCHGraph& cch,
    const TimeDependentGraph& graph,
    ArcId arc_id,
    Timestamp t_start,
    Timestamp t_end,
    Timestamp period_offset,
    ProfileCache& cache) {
    const CCHArc& arc = cch.arc(arc_id);
    const std::size_t m = arc.expansions.size();
    const Timestamp P = DEFAULT_PERIOD;

    // Collect (sub_start, sub_end, exp_idx) covering [t_start, t_end] in local [0, P]
    const Timestamp loc_s = t_start - period_offset;
    const Timestamp loc_e = t_end - period_offset;

    std::vector<Breakpoint> out;
    auto emit_piece = [&](Timestamp s_loc, Timestamp e_loc, const Expansion& exp) {
        if (e_loc <= s_loc + EPS) return;
        const Timestamp abs_s = s_loc + period_offset;
        const Timestamp abs_e = e_loc + period_offset;
        if (exp.is_original()) {
            append_interval_piece(out, graph.arc(exp.first_arc).profile.slice_interval(abs_s, abs_e));
        } else if (exp.is_triangle()) {
            std::vector<Breakpoint> f1_seg =
                cch_reconstruct_interval(cch, graph, exp.first_arc, abs_s, abs_e, cache);
            if (f1_seg.empty()) return;
            const Timestamp a_s = abs_s + f1_seg.front().travel_time;
            const Timestamp a_e = abs_e + f1_seg.back().travel_time;
            std::vector<Breakpoint> f2_seg =
                cch_reconstruct_interval(cch, graph, exp.second_arc, a_s, a_e, cache);
            if (f2_seg.empty()) return;
            std::vector<Breakpoint> linked;
            TravelTimeProfile::link_segments(f2_seg, f1_seg, linked);
            append_interval_piece(out, linked);
        }
    };

    // If first expansion starts after 0, the last expansion wraps over [0, expansions[0].start_time]
    if (arc.expansions[0].start_time > EPS) {
        const Timestamp s = std::max(loc_s, 0.0);
        const Timestamp e = std::min(loc_e, arc.expansions[0].start_time);
        emit_piece(s, e, arc.expansions.back());
    }

    for (std::size_t idx = 0; idx < m; ++idx) {
        const Timestamp iv_s = arc.expansions[idx].start_time;
        const Timestamp iv_e = (idx + 1 < m) ? arc.expansions[idx + 1].start_time : P;
        const Timestamp s = std::max(loc_s, iv_s);
        const Timestamp e = std::min(loc_e, iv_e);
        emit_piece(s, e, arc.expansions[idx]);
    }
    return out;
}

} // namespace

Duration cch_eval(const CCHGraph& cch,
                  const TimeDependentGraph& graph,
                  ArcId arc_id,
                  Timestamp tau) {
    if (arc_id == INVALID_ARC || arc_id >= cch.num_arcs()) {
        return INF_TIME;
    }

    const CCHArc& arc = cch.arc(arc_id);
    if (arc.expansions.empty()) {
        if (arc.orig_arc != INVALID_ARC) {
            return graph.arc(arc.orig_arc).profile.evaluate(tau);
        }
        return INF_TIME;
    }

    const Timestamp tau_mod = normalize_time(tau, DEFAULT_PERIOD);
    const Expansion& exp = find_expansion_at(arc.expansions, tau_mod);

    if (exp.is_original()) {
        return graph.arc(exp.first_arc).profile.evaluate(tau);
    }

    if (exp.is_triangle()) {
        const Duration d1 = cch_eval(cch, graph, exp.first_arc, tau);
        if (d1 >= INF_TIME) return INF_TIME;
        const Duration d2 = cch_eval(cch, graph, exp.second_arc, tau + d1);
        if (d2 >= INF_TIME) return INF_TIME;
        return d1 + d2;
    }

    return INF_TIME;
}

UnpackResult cch_unpack(const CCHGraph& cch,
                        const TimeDependentGraph& graph,
                        ArcId arc_id,
                        Timestamp tau) {
    UnpackResult res;
    const Duration d = unpack_rec(cch, graph, arc_id, tau, res.orig_arcs);
    if (d >= INF_TIME || res.orig_arcs.empty()) {
        res.orig_arcs.clear();
        return res;
    }
    res.found = true;
    res.travel_time = d;
    res.path = build_node_path(graph, res.orig_arcs);
    return res;
}

UnpackResult cch_unpack_path(const CCHGraph& cch,
                             const TimeDependentGraph& graph,
                             const std::vector<ArcId>& cch_arcs,
                             Timestamp tau) {
    UnpackResult res;
    if (cch_arcs.empty()) return res;

    Duration total = 0.0;
    for (ArcId a : cch_arcs) {
        const Duration d = unpack_rec(cch, graph, a, tau + total, res.orig_arcs);
        if (d >= INF_TIME) {
            res.orig_arcs.clear();
            return res;
        }
        total += d;
    }
    if (res.orig_arcs.empty()) return res;

    res.found = true;
    res.travel_time = total;
    res.path = build_node_path(graph, res.orig_arcs);
    return res;
}

std::vector<Breakpoint> cch_reconstruct_interval(const CCHGraph& cch,
                                                 const TimeDependentGraph& graph,
                                                 ArcId arc_id,
                                                 Timestamp t_start,
                                                 Timestamp t_end,
                                                 ProfileCache& cache) {
    if (arc_id == INVALID_ARC || arc_id >= cch.num_arcs() || t_end < t_start - EPS) {
        return {};
    }

    auto it = cache.find(arc_id);
    if (it != cache.end()) {
        return it->second.slice_interval(t_start, t_end);
    }

    const CCHArc& arc = cch.arc(arc_id);
    if (arc.expansions.empty()) {
        if (arc.orig_arc != INVALID_ARC) {
            return graph.arc(arc.orig_arc).profile.slice_interval(t_start, t_end);
        }
        return {};
    }

    const Timestamp P = DEFAULT_PERIOD;
    const long long k_start = static_cast<long long>(std::floor(t_start / P));
    const long long k_end = static_cast<long long>(std::floor((t_end - EPS) / P));

    std::vector<Breakpoint> result;
    for (long long k = k_start; k <= k_end; ++k) {
        const Timestamp offset = static_cast<double>(k) * P;
        const Timestamp seg_s = std::max(t_start, offset);
        const Timestamp seg_e = std::min(t_end, offset + P);
        if (seg_e <= seg_s + EPS) continue;
        auto piece = reconstruct_interval_single_period(cch, graph, arc_id, seg_s, seg_e, offset, cache);
        append_interval_piece(result, piece);
    }
    return result;
}

const TravelTimeProfile& cch_reconstruct_profile(const CCHGraph& cch,
                                                 const TimeDependentGraph& graph,
                                                 ArcId arc_id,
                                                 ProfileCache& cache) {
    auto it = cache.find(arc_id);
    if (it != cache.end()) {
        return it->second;
    }

    if (arc_id == INVALID_ARC || arc_id >= cch.num_arcs()) {
        return cache.emplace(arc_id, TravelTimeProfile{}).first->second;
    }

    const CCHArc& arc = cch.arc(arc_id);
    if (arc.expansions.empty()) {
        if (arc.orig_arc != INVALID_ARC) {
            return cache.emplace(arc_id, graph.arc(arc.orig_arc).profile).first->second;
        }
        return cache.emplace(arc_id, TravelTimeProfile{}).first->second;
    }

    // Reconstruct directly over [0, DEFAULT_PERIOD) following active expansion intervals.
    std::vector<Breakpoint> pts =
        cch_reconstruct_interval(cch, graph, arc_id, 0.0, DEFAULT_PERIOD, cache);
    if (pts.empty()) {
        return cache.emplace(arc_id, TravelTimeProfile{}).first->second;
    }
    if (pts.size() > 1 && std::abs(pts.back().departure_time - DEFAULT_PERIOD) <= EPS) {
        pts.pop_back();
    }
    (void)&merge_segments_dual_buffer;
    TravelTimeProfile reconstructed(std::move(pts), DEFAULT_PERIOD);
    return cache.emplace(arc_id, std::move(reconstructed)).first->second;
}

TravelTimeProfile cch_reconstruct_profile(const CCHGraph& cch,
                                          const TimeDependentGraph& graph,
                                          ArcId arc_id) {
    ProfileCache cache;
    return cch_reconstruct_profile(cch, graph, arc_id, cache);
}

} // namespace catchup
