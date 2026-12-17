#pragma once

#include "graph/plf.hpp"
#include "graph/td_graph.hpp"
#include "utils/types.hpp"
#include <cstdint>
#include <istream>
#include <string>

namespace catchup {

// Great-circle distance in meters between two WGS-84 coordinates.
double haversine_meters(double lat1, double lon1, double lat2, double lon2);

// Generate a realistic 24h FIFO-compliant rush-hour TravelTimeProfile with morning (~08:30)
// and evening (~18:00) congestion peaks.
TravelTimeProfile generate_rush_hour_profile(Duration free_flow_sec,
                                             double morning_severity = 0.6,
                                             double evening_severity = 0.8,
                                             std::size_t samples = 24);

// Generate a synthetic city road network (rows x cols grid with arterial corridors and
// deterministic rush-hour congestion) centered around (center_lat, center_lon).
TimeDependentGraph generate_city_grid(int rows,
                                      int cols,
                                      double center_lat = 28.6139,
                                      double center_lon = 77.2090,
                                      double spacing_deg = 0.005,
                                      uint32_t seed = 42);

// Load a TimeDependentGraph from a text stream:
//   N M
//   <node_id> <lat> <lon>   (N lines)
//   <from> <to> <k> <t0> <d0> ... <t_{k-1}> <d_{k-1}>   (M lines)
TimeDependentGraph load_graph_from_stream(std::istream& in);
TimeDependentGraph load_graph_from_file(const std::string& path);

// Load a 9th DIMACS Challenge graph (.gr) with optional coordinates (.co) and
// time-dependent PLF profile overlay (.td: lines of "u v k t0 d0 ...").
// When `td_in` is null and `synthesize_rush_hour` is true, deterministic rush-hour
// profiles are generated from edge weights scaled by `weight_to_seconds`.
TimeDependentGraph load_dimacs_from_streams(std::istream& gr_in,
                                            std::istream* co_in = nullptr,
                                            std::istream* td_in = nullptr,
                                            double weight_to_seconds = 0.1,
                                            bool synthesize_rush_hour = true);
TimeDependentGraph load_dimacs_from_files(const std::string& gr_path,
                                          const std::string& co_path = "",
                                          const std::string& td_path = "",
                                          double weight_to_seconds = 0.1,
                                          bool synthesize_rush_hour = true);

// Load a graph from CSV streams/files:
//   nodes.csv: id,lat,lon (optional header line)
//   edges.csv: from,to,travel_time_sec (or from,to,t0:d0;t1:d1;...; optional header)
TimeDependentGraph load_csv_from_streams(std::istream& nodes_in,
                                         std::istream& edges_in,
                                         bool synthesize_rush_hour = true);
TimeDependentGraph load_csv_from_files(const std::string& nodes_path,
                                       const std::string& edges_path,
                                       bool synthesize_rush_hour = true);

// Load an OSM Overpass JSON export ("elements" with "node"/"way") or simplified
// {"nodes":[...], "edges":[...]} JSON into a TimeDependentGraph.
TimeDependentGraph load_osm_json_from_stream(std::istream& in,
                                             bool synthesize_rush_hour = true);
TimeDependentGraph load_osm_json_from_file(const std::string& path,
                                           bool synthesize_rush_hour = true);

// Snap a (lat, lon) coordinate to the nearest node in `graph`.
NodeId find_nearest_node(const TimeDependentGraph& graph, double lat, double lon);

} // namespace catchup
