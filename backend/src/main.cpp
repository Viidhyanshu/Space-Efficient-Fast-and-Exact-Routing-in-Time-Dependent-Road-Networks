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

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--port" && i + 1 < argc) {
            port = static_cast<uint16_t>(std::stoi(argv[++i]));
        } else if (arg == "--grid" && i + 2 < argc) {
            grid_rows = std::stoi(argv[++i]);
            grid_cols = std::stoi(argv[++i]);
        } else if (arg == "--graph" && i + 1 < argc) {
            graph_path = argv[++i];
        }
    }

    TimeDependentGraph graph =
        graph_path.empty() ? generate_city_grid(grid_rows, grid_cols)
                           : load_graph_from_file(graph_path);

    RoutingEngine engine(std::move(graph));
    std::cout << "CATCHUp RoutingEngine ready: " << engine.stats_json() << "\n";

    HttpServer server(engine);
    if (!server.serve(port)) {
        std::cerr << "Failed to bind HTTP server on port " << port << "\n";
        return 1;
    }
    return 0;
}
