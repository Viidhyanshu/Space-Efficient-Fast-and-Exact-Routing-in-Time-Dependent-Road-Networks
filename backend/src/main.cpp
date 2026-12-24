#include "api/http_server.hpp"
#include "api/routing_engine.hpp"
#include "utils/network_loader.hpp"
#include <cstdlib>
#include <iostream>
#include <string>

using namespace catchup;

int main(int argc, char** argv) {
    uint16_t port = 8080;
    int grid_rows = 12;
    int grid_cols = 12;
    std::string graph_path;
    std::string dimacs_gr;
    std::string dimacs_co;
    std::string dimacs_td;
    std::string csv_nodes;
    std::string csv_edges;
    std::string osm_path;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--port" && i + 1 < argc) {
            port = static_cast<uint16_t>(std::stoi(argv[++i]));
        } else if (arg == "--grid" && i + 2 < argc) {
            grid_rows = std::stoi(argv[++i]);
            grid_cols = std::stoi(argv[++i]);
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
        }
    }

    TimeDependentGraph graph;
    if (!dimacs_gr.empty()) {
        graph = load_dimacs_from_files(dimacs_gr, dimacs_co, dimacs_td);
    } else if (!csv_nodes.empty()) {
        graph = load_csv_from_files(csv_nodes, csv_edges);
    } else if (!osm_path.empty()) {
        graph = load_osm_json_from_file(osm_path);
    } else if (!graph_path.empty()) {
        graph = load_graph_from_file(graph_path);
    } else {
        graph = generate_city_grid(grid_rows, grid_cols);
    }

    RoutingEngine engine(std::move(graph));
    std::cout << "CATCHUp RoutingEngine ready: " << engine.stats_json() << "\n";

    const char* bind_env = std::getenv("BIND_ADDR");
    std::string bind_addr = (bind_env != nullptr && bind_env[0] != '\0')
                                ? std::string(bind_env)
                                : std::string("127.0.0.1");

    HttpServer server(engine);
    if (!server.serve(port, bind_addr)) {
        std::cerr << "Failed to bind HTTP server on " << bind_addr << ":" << port << "\n";
        return 1;
    }
    return 0;
}
