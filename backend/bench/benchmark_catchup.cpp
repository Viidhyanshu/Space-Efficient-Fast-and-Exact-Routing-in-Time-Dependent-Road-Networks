#include "algorithms/cch_ea.hpp"
#include "algorithms/cch_profile.hpp"
#include "algorithms/td_dijkstra.hpp"
#include "cch/cch_customization.hpp"
#include "cch/contraction_order.hpp"
#include "utils/network_loader.hpp"
#include <cassert>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <random>
#include <vector>

using namespace catchup;

namespace {

void run_graph_benchmark(const std::string& label,
                         const TimeDependentGraph& g,
                         std::size_t beta = DEFAULT_APPROX_THRESHOLD_BETA,
                         bool run_profile = true) {
    const std::size_t n = g.num_nodes();
    std::size_t input_bps = 0;
    for (ArcId a = 0; a < static_cast<ArcId>(g.num_arcs()); ++a) {
        input_bps += g.arc(a).profile.complexity();
    }
    const double input_kb = static_cast<double>(input_bps * sizeof(Breakpoint)) / 1024.0;

    // Phase 1: Contraction Order + CCHGraph::build
    const auto p1_t0 = std::chrono::steady_clock::now();
    std::vector<NodeId> order = compute_inertial_nested_dissection_order(g, 16);
    CCHGraph cch = CCHGraph::build(g, order);
    const auto p1_t1 = std::chrono::steady_clock::now();
    const double phase1_ms = std::chrono::duration<double, std::milli>(p1_t1 - p1_t0).count();

    // Phase 2: Customization
    CustomizationStats cust = customize_cch(cch, g, beta, DEFAULT_APPROX_EPSILON);

    std::size_t single_exp_arcs = 0;
    for (ArcId a = 0; a < static_cast<ArcId>(cch.num_arcs()); ++a) {
        if (cch.arc(a).is_relevant() && cch.arc(a).expansions.size() == 1) {
            ++single_exp_arcs;
        }
    }
    const double single_pct = (cust.relevant_arcs > 0)
        ? (100.0 * static_cast<double>(single_exp_arcs) / static_cast<double>(cust.relevant_arcs))
        : 0.0;
    const double exp_per_arc = (cust.relevant_arcs > 0)
        ? (static_cast<double>(cust.total_expansions) / static_cast<double>(cust.relevant_arcs))
        : 0.0;
    const double exp_kb = static_cast<double>(cust.total_expansions * sizeof(Expansion)) / 1024.0;

    std::cout << "=== " << label
              << " (N=" << n << ", M=" << g.num_arcs() << ", beta=" << beta << ") ===\n"
              << std::fixed << std::setprecision(2)
              << "  Phase 1 (ND + CCH):   " << phase1_ms << " ms"
              << " | CCH edges=" << cch.num_edges() << "\n"
              << "  Phase 2 (Customize):  " << cust.elapsed_ms << " ms"
              << " | Expansions=" << cust.total_expansions
              << " (" << exp_kb << " KB @ 16B/exp vs " << input_kb << " KB input)"
              << " | " << exp_per_arc << " exp/arc, " << single_pct << "% single-exp\n";

    // Generate 20 deterministic OD queries
    std::mt19937 rng(12345);
    std::uniform_int_distribution<NodeId> node_dist(0, static_cast<NodeId>(n - 1));
    std::uniform_real_distribution<Timestamp> dep_dist(0.0, DEFAULT_PERIOD - 1.0);

    CCHEarliestArrival cch_ea(cch, g);
    TDDijkstra dijk(g);

    double ea_total_ms = 0.0;
    double dijk_total_ms = 0.0;
    std::size_t ea_pops = 0;
    std::size_t dijk_pops = 0;
    const int num_ea_queries = 20;

    for (int i = 0; i < num_ea_queries; ++i) {
        NodeId s = node_dist(rng);
        NodeId t = node_dist(rng);
        Timestamp tau = dep_dist(rng);

        auto r_cch = cch_ea.query(s, t, tau);
        auto r_dijk = dijk.query(s, t, tau);
        assert(r_cch.found == r_dijk.found);
        if (r_cch.found) {
            assert(std::abs(r_cch.travel_time - r_dijk.travel_time) <= 1e-4);
        }

        ea_total_ms += r_cch.execution_time_ms;
        dijk_total_ms += r_dijk.execution_time_ms;
        ea_pops += r_cch.queue_pops;
        dijk_pops += r_dijk.queue_pops;
    }

    const double avg_ea_ms = ea_total_ms / num_ea_queries;
    const double avg_dijk_ms = dijk_total_ms / num_ea_queries;
    const double speedup = (avg_ea_ms > 0.0) ? (avg_dijk_ms / avg_ea_ms) : 1.0;

    std::cout << "  CCH-EA vs TD-Dijkstra (20 queries, 100% exact):\n"
              << "    CCH-EA:      " << avg_ea_ms << " ms/query"
              << " (avg pops=" << (ea_pops / num_ea_queries) << ")\n"
              << "    TD-Dijkstra: " << avg_dijk_ms << " ms/query"
              << " (avg pops=" << (dijk_pops / num_ea_queries) << ")"
              << " | Speedup=" << speedup << "x\n";

    if (run_profile) {
        // CCH-Profile Table-4 breakdown over 5 OD pairs
        CCHProfile profiler(cch, g);
        double corr_ms = 0.0;
        double reco_ms = 0.0;
        double cont_ms = 0.0;
        double extr_ms = 0.0;
        double tot_ms = 0.0;
        double iv_ms = 0.0;
        const int num_prof_queries = 5;

        for (int i = 0; i < num_prof_queries; ++i) {
            NodeId s = node_dist(rng);
            NodeId t = node_dist(rng);
            auto pr = profiler.query(s, t);
            assert(pr.found);
            corr_ms += pr.corridor_time_ms;
            reco_ms += pr.reconstruct_time_ms;
            cont_ms += pr.contract_time_ms;
            extr_ms += pr.extract_time_ms;
            tot_ms += pr.total_time_ms;

            auto ir = profiler.query_interval(s, t, 25200.0, 36000.0);
            assert(ir.found);
            iv_ms += ir.execution_time_ms;
        }

        std::cout << "  CCH-Profile Table-4 Breakdown (avg over 5 queries):\n"
                  << "    Corridor=" << (corr_ms / num_prof_queries) << " ms"
                  << " | Reconstruct=" << (reco_ms / num_prof_queries) << " ms"
                  << " | Contract=" << (cont_ms / num_prof_queries) << " ms"
                  << " | Extract=" << (extr_ms / num_prof_queries) << " ms"
                  << " | Total=" << (tot_ms / num_prof_queries) << " ms\n"
                  << "  CCH-Interval (07:00-10:00): " << (iv_ms / num_prof_queries) << " ms/query\n\n";
    } else {
        std::cout << "\n";
    }
}

} // namespace

int main(int argc, char** argv) {
    std::cout << "CATCHUp Benchmark Suite (Space-Efficient, Fast and Exact Time-Dependent Routing)\n\n";

    std::size_t beta = DEFAULT_APPROX_THRESHOLD_BETA;
    std::string graph_path;
    std::string dimacs_gr;
    std::string dimacs_co;
    std::string dimacs_td;
    std::string csv_nodes;
    std::string csv_edges;
    std::string osm_path;
    int custom_rows = 0;
    int custom_cols = 0;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--beta" && i + 1 < argc) {
            beta = static_cast<std::size_t>(std::stoul(argv[++i]));
        } else if (arg == "--graph" && i + 1 < argc) {
            graph_path = argv[++i];
        } else if (arg == "--dimacs" && i + 1 < argc) {
            dimacs_gr = argv[++i];
            if (i + 1 < argc && argv[i + 1][0] != '-') dimacs_co = argv[++i];
            if (i + 1 < argc && argv[i + 1][0] != '-') dimacs_td = argv[++i];
        } else if (arg == "--csv" && i + 2 < argc) {
            csv_nodes = argv[++i];
            csv_edges = argv[++i];
        } else if (arg == "--osm" && i + 1 < argc) {
            osm_path = argv[++i];
        } else if (arg == "--grid" && i + 2 < argc) {
            custom_rows = std::stoi(argv[++i]);
            custom_cols = std::stoi(argv[++i]);
        }
    }

    if (!dimacs_gr.empty()) {
        run_graph_benchmark("DIMACS (" + dimacs_gr + ")",
                            load_dimacs_from_files(dimacs_gr, dimacs_co, dimacs_td), beta, false);
        return 0;
    }
    if (!csv_nodes.empty()) {
        run_graph_benchmark("CSV (" + csv_nodes + ")",
                            load_csv_from_files(csv_nodes, csv_edges), beta, false);
        return 0;
    }
    if (!osm_path.empty()) {
        run_graph_benchmark("OSM JSON (" + osm_path + ")",
                            load_osm_json_from_file(osm_path), beta, false);
        return 0;
    }
    if (!graph_path.empty()) {
        run_graph_benchmark("Graph (" + graph_path + ")",
                            load_graph_from_file(graph_path), beta, false);
        return 0;
    }
    if (custom_rows > 0 && custom_cols > 0) {
        run_graph_benchmark("Grid " + std::to_string(custom_rows) + "x" + std::to_string(custom_cols),
                            generate_city_grid(custom_rows, custom_cols), beta, false);
        return 0;
    }

    run_graph_benchmark("Grid 10x10", generate_city_grid(10, 10));
    run_graph_benchmark("Grid 20x20", generate_city_grid(20, 20));
    run_graph_benchmark("Grid 30x30", generate_city_grid(30, 30));
    run_graph_benchmark("Grid 30x30 (beta=8)", generate_city_grid(30, 30), 8, false);
    run_graph_benchmark("Grid 50x50", generate_city_grid(50, 50), DEFAULT_APPROX_THRESHOLD_BETA, false);
    return 0;
}
