#pragma once

#include "algorithms/cch_ea.hpp"
#include "algorithms/cch_profile.hpp"
#include "algorithms/query_result.hpp"
#include "algorithms/td_dijkstra.hpp"
#include "cch/cch_customization.hpp"
#include "cch/cch_graph.hpp"
#include "graph/td_graph.hpp"
#include "utils/types.hpp"
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace catchup {

// Unified RouteWise routing engine facade (Phases 1, 2, 3 + JSON serialization).
class RoutingEngine {
public:
    explicit RoutingEngine(TimeDependentGraph graph,
                           std::size_t beta = DEFAULT_APPROX_THRESHOLD_BETA,
                           Duration epsilon = DEFAULT_APPROX_EPSILON);

    // Point-to-point Earliest-Arrival queries (CCH-EA)
    EarliestArrivalResult query_ea(NodeId source, NodeId target, Timestamp dep_time) const;
    EarliestArrivalResult query_ea_coords(double src_lat, double src_lon,
                                          double dst_lat, double dst_lon,
                                          Timestamp dep_time) const;

    // 24-hour Profile queries (CCH-Profile)
    ProfileQueryResult query_profile(NodeId source, NodeId target) const;
    ProfileQueryResult query_profile_coords(double src_lat, double src_lon,
                                            double dst_lat, double dst_lon) const;

    // Departure-time Window queries (CCH-Interval)
    IntervalQueryResult query_interval(NodeId source, NodeId target,
                                       Timestamp window_start, Timestamp window_end) const;
    IntervalQueryResult query_interval_coords(double src_lat, double src_lon,
                                              double dst_lat, double dst_lon,
                                              Timestamp window_start, Timestamp window_end) const;

    // Baseline TD-Dijkstra query for exactness & speedup comparison
    EarliestArrivalResult query_dijkstra_baseline(NodeId source, NodeId target,
                                                  Timestamp dep_time) const;

    // Phase 2 live traffic re-customization
    CustomizationStats update_arc_profile(ArcId arc_id, TravelTimeProfile profile,
                                            bool enforce_fifo = false);
    CustomizationStats apply_congestion_multiplier(ArcId arc_id, double multiplier);
    CustomizationStats apply_congestion_multipliers(
        const std::vector<std::pair<ArcId, double>>& updates);
    void swap_customized(TimeDependentGraph new_graph,
                         CCHGraph new_cch,
                         CustomizationStats new_stats);
    std::size_t beta() const { return beta_; }
    Duration epsilon() const { return epsilon_; }

    // Return true if both coordinates fall within the loaded graph's bounding box (with padding).
    bool covers_coords(double src_lat, double src_lon,
                       double dst_lat, double dst_lon,
                       double pad = 0.002) const;

    // Replace the active graph (e.g. with a real OSM road network) and run Phase 1 + Phase 2.
    void load_graph(TimeDependentGraph new_graph);

    // Graph & CCH accessors
    const TimeDependentGraph& graph() const { return graph_; }
    const CCHGraph& cch() const { return cch_; }
    const CustomizationStats& customization_stats() const { return customization_stats_; }
    double phase1_time_ms() const { return phase1_time_ms_; }

    // JSON serialization helpers for HTTP API
    std::string stats_json() const;
    std::string ea_to_json(const EarliestArrivalResult& res,
                           const EarliestArrivalResult* baseline = nullptr) const;
    std::string profile_to_json(const ProfileQueryResult& res) const;
    std::string interval_to_json(const IntervalQueryResult& res) const;

private:
    TimeDependentGraph graph_;
    CCHGraph cch_;
    std::size_t beta_;
    Duration epsilon_;
    double phase1_time_ms_ = 0.0;
    CustomizationStats customization_stats_;

    void append_path_coords_json(std::string& out, const std::vector<NodeId>& path) const;
};

} // namespace catchup
