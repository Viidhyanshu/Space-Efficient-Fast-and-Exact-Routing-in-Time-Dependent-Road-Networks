# RouteWise — CATCHUp Time-Dependent Routing Engine

A C++20 routing engine with a Next.js / MapLibre frontend that implements **CATCHUp** — *Customizable Approximated Time-dependent Contraction Hierarchies through Unpacking* — from the paper:

> Ben Strasser, Dorothea Wagner, Tim Zeitz.
> **Space-Efficient, Fast and Exact Routing in Time-Dependent Road Networks.**
> *Algorithms* 14(3), 2021 (extended version of the ESA 2020 paper). [arXiv:1910.12726](https://arxiv.org/abs/1910.12726)

The engine answers **"what is the fastest route if I leave at 08:30?"** — not just "what is the shortest route?" — and it does so exactly, with a small index.

---

## Table of contents

1. [Why time-dependent routing?](#1-why-time-dependent-routing)
2. [The core idea](#2-the-core-idea)
3. [System architecture](#3-system-architecture)
4. [How it works](#4-how-it-works)
   - [4.1 Preprocessing pipeline](#41-preprocessing-pipeline)
   - [4.2 Customization](#42-customization-phase-2)
   - [4.3 Earliest-arrival query](#43-earliest-arrival-query-cch-ea)
   - [4.4 Profile query](#44-profile-query-cch-profile)
   - [4.5 Live traffic updates](#45-live-traffic-updates)
5. [Data model](#5-data-model)
6. [Paper-to-code mapping](#6-paper-to-code-mapping)
7. [Quick start](#7-quick-start)
8. [REST API](#8-rest-api)
9. [Loading real road networks](#9-loading-real-road-networks)
10. [Frontend](#10-frontend)
11. [Verification and results](#11-verification-and-results)
12. [Differences from the paper and known limitations](#12-differences-from-the-paper-and-known-limitations)
13. [Project structure](#13-project-structure)
14. [Roadmap](#14-roadmap)
15. [References](#15-references)

---

## 1. Why time-dependent routing?

In a classic road graph every street has one fixed weight, and the shortest path is the same at 03:00 and at 17:30. Real roads are not like that: a ring road that takes 10 minutes at night can take 25 minutes in the evening rush.

In a **time-dependent** graph every road segment `uv` has a travel-time function `f_uv(τ)` — *"if you enter this segment at time τ, it takes `f_uv(τ)` seconds"*. The best route now depends on when you leave.

```mermaid
xychart-beta
    title "Travel time of one road segment over a day (illustrative rush-hour shape)"
    x-axis ["00h", "04h", "08h", "12h", "16h", "20h", "24h"]
    y-axis "Travel time [s]" 10 --> 30
    line [12, 12, 26, 18, 18, 28, 12]
```

Two properties are assumed throughout:

| Property | Meaning | Why it matters |
| --- | --- | --- |
| **Periodic** | Functions repeat every 24 h (`DEFAULT_PERIOD = 86400 s`). | One day of data describes every day. |
| **FIFO** | Leaving later never lets you arrive earlier: `σ ≤ τ ⇒ σ + f(σ) ≤ τ + f(τ)`. | Dijkstra's greedy "settle once" argument stays valid. Without FIFO the problem is NP-hard. |

The engine represents each `f` as a **piecewise linear function (PLF)**: a list of 16-byte breakpoints `(departure_time, travel_time)`.

---

## 2. The core idea

Fast routing uses **Contraction Hierarchies (CH)**: nodes are ranked by importance and *shortcut* arcs skip over unimportant nodes, so a query only explores a few shortcuts.

In a time-dependent graph, the classic approach stores a **travel-time function on every shortcut**. Those functions accumulate the breakpoints of everything they bypass, so the index explodes (hundreds of GB on a continental network).

**CATCHUp's trick: store *which path* a shortcut stands for, not how long it takes.**

```mermaid
flowchart LR
    subgraph Classic["Classic time-dependent CH"]
        direction LR
        A1["shortcut u→v"] --> B1["stores f_uv: a PLF with thousands of breakpoints"]
    end
    subgraph Catchup["CATCHUp"]
        direction LR
        A2["shortcut u→v"] --> B2["stores expansions: which triangle is fastest, valid from time π"]
    end
    Classic -.->|"huge index"| X(("memory"))
    Catchup -.->|"≈1.1 expansions per arc"| Y(("small index"))
```

A shortcut `u→v` always bypasses a *lower triangle* `[u, w, v]`. Several triangles may exist, and which one is fastest changes over the day. The shortcut stores a short list of **expansions** `(π, uw, wv)`: *"from time π on, go via `w` using arcs `uw` and `wv`"*.

```mermaid
flowchart LR
    u((u)) -- "shortcut uv" --> v((v))
    u --- w1((w1)) --- v
    u --- w2((w2)) --- v
    classDef n fill:#e8f0fe,stroke:#4f81bd;
    class u,v,w1,w2 n;
```

| From time π | Expansion |
| --- | --- |
| 00:00 | `u→w1`, `w1→v` |
| 07:32 | `u→w2`, `w2→v` |
| 15:42 | `u→w1`, `w1→v` |

The fastest path changes far less often than the travel time itself, so this list stays tiny. The travel time of a shortcut is then **derived lazily**: look up the right expansion, recurse into the two arcs, and evaluate the original road segments at the right clock time.

Reference result reported by the paper for this idea (index size, log scale):

![Index size reported in the paper](docs/img/paper_index_size.png)

*These are the paper's numbers (Table 5), not measurements of this repository. See [section 11](#11-verification-and-results) for what this repository measures.*

---

## 3. System architecture

```mermaid
flowchart TB
    subgraph Client["Browser"]
        UI["Next.js 16 + React 19 + TypeScript"]
        MAP["MapLibre GL JS map"]
        PANEL["Directions panel, 24 h departure slider, profile chart"]
        UI --- MAP
        UI --- PANEL
    end

    subgraph NextAPI["Next.js route handlers"]
        GEO["/api/geocode"]
        OSM["/api/osm-graph"]
    end

    subgraph Backend["C++20 backend (bin/routing_engine)"]
        HTTP["HTTP server"]
        ENG["RoutingEngine facade"]
        subgraph Core["CATCHUp core"]
            PLF["PLF: link, merge, approximate"]
            TDG["TimeDependentGraph"]
            ORD["Ordering: nested dissection"]
            CCH["CCHGraph + expansions"]
            CUS["customize_cch"]
            EA["CCH-EA query"]
            PRO["CCH-Profile / CCH-Interval"]
            BASE["TD-Dijkstra baseline"]
        end
        LOAD["Network loaders: DIMACS, CSV, OSM JSON, synthetic grid"]
    end

    UI -->|"REST/JSON"| HTTP
    UI --> NextAPI
    HTTP --> ENG
    ENG --> EA & PRO & BASE & CUS
    LOAD --> TDG
    TDG --> ORD --> CCH --> CUS
    CUS --> CCH
    EA --> CCH
    PRO --> CCH
    PLF -.-> CUS
    PLF -.-> PRO
```

**Tech stack**

| Layer | Technology |
| --- | --- |
| API gateway | Go 1.22+ (`net/http`, zero external deps): rate limiting, security headers, CORS allowlist, 128-bit session-bound `graph_id` tokens, Redis/LRU cache, traffic batching, `/metrics` |
| Routing engine | C++20, no third-party runtime dependencies, thread-safe `GraphStore`, bounded worker pool, `std::thread` for parallel customization |
| Cache (optional) | Redis 7 (`allkeys-lru`) with automatic bounded in-memory LRU fallback |
| Frontend | Next.js 16, React 19, TypeScript 5, Tailwind CSS 4, MapLibre GL JS |
| Build / test | `make`, `go test -race`, `docker compose`, `k6` load test |

---

## 4. How it works

### 4.1 Preprocessing pipeline

```mermaid
flowchart LR
    IN["Road network with travel-time PLFs"] --> P1
    subgraph P1["Phase 1 — topology only (no weights)"]
        direction TB
        O["Node ordering: geographic nested dissection"] --> C["Symbolic contraction → CCH supergraph"]
    end
    P1 --> P2
    subgraph P2["Phase 2 — customization (uses travel times)"]
        direction TB
        S["Scalar bound precustomization"] --> R["Lower-triangle relaxation: link, merge, approximate"]
        R --> X["Per-arc expansions + min/max bounds"]
    end
    P2 --> IDX[("Index: expansions + bounds")]
    IDX --> Q1["Earliest-arrival queries"]
    IDX --> Q2["Profile queries"]
```

- **Phase 1** depends only on the graph's *shape*. It is computed once and reused when traffic changes.
- **Phase 2** depends on the travel-time functions. It is the only part that re-runs on a traffic update.

### 4.2 Customization (Phase 2)

Arcs are processed bottom-up (ascending rank). For each arc `uv`, every lower triangle `[u, w, v]` is relaxed:

```mermaid
flowchart TD
    A["Next arc uv"] --> B["Enumerate lower triangles, sorted by lower bound b_uw + b_wv"]
    B --> C{"Scalar bounds: triangle can't beat uv?"}
    C -- "yes" --> B
    C -- "no" --> D["g = link of f_uw and f_wv"]
    D --> E{"One PLF strictly below the other?"}
    E -- "yes" --> F["Skip merge"]
    E -- "no" --> G["f_uv = merge of f_uv and g"]
    G --> H["Record new expansions where g is faster"]
    F --> B
    H --> I{"More than β breakpoints?"}
    I -- "yes" --> J["Approximate: lower and upper bound PLFs, max spread ε"]
    I -- "no" --> K["Keep exact PLF"]
    J --> L["Update min/max bounds"]
    K --> L
    L --> M["Drop working PLFs no longer needed"]
```

**Approximation without losing exactness.** Working PLFs grow complex as ranks rise. When a function exceeds `β` breakpoints (default 1000) it is replaced by a **lower** and an **upper** bound function that differ by at most `ε` (default 1.0 s), computed with Douglas–Peucker and then tightened. Where the bounds of two candidates overlap, the *exact* PLF is lazily reconstructed from the expansions so that expansions stay exact. `β` and `ε` affect speed and memory, **never correctness**.

**Parallelism.** Nodes at the same elimination-tree level are customized in parallel (`std::thread`). Working PLFs are released after their last use level.

### 4.3 Earliest-arrival query (CCH-EA)

Given source `s`, target `t` and departure time `τ`, find the earliest arrival at `t`.

```mermaid
sequenceDiagram
    autonumber
    participant Q as CCH-EA
    participant T as Elimination tree
    participant PQ as Priority queue
    participant X as Expansions
    participant G as Original arcs

    Q->>T: Walk s and t to the root (ancestor sets)
    T-->>Q: Upward search spaces
    Q->>Q: Scalar min/max bounds, best_upper, A* potentials
    Q->>PQ: push(s, key = g + h)
    loop until target settled or key > best_upper
        PQ-->>Q: pop entry
        alt node entry
            Q->>PQ: push upward / downward arcs (bound-pruned)
        else shortcut entry
            Q->>X: binary search expansion valid at current time
            X-->>Q: triangle (uw, wv) or original arc
            Q->>PQ: push uw now, defer wv on a continuation stack
        end
        opt original arc reached
            Q->>G: evaluate PLF at current clock time
            G-->>Q: travel time
        end
    end
    Q->>Q: Reconstruct CCH arc sequence, unpack to road path
```

Key techniques (paper Sec. 2.4.1):

- **Elimination-tree search spaces** replace a bidirectional priority-queue search.
- **Lazy, one-level-at-a-time unpacking**: only the first arc of a shortcut's triangle is unpacked immediately; the second waits on a continuation stack, so shared sub-paths are not unpacked twice.
- **A\* with lower-bound potentials.** The potentials are *not* feasible (a node can be popped more than once), so the search re-opens nodes when a better distance is found. Termination is still correct because every potential is admissible.

Travel time along a path is evaluated by advancing the clock:

```
EVAL([v1, …, vk], τ) = f_{v1 v2}(τ) + EVAL([v2, …, vk], τ + f_{v1 v2}(τ))
```

### 4.4 Profile query (CCH-Profile)

A profile query returns the fastest travel time **as a function of departure time** for a whole day, plus which route is best in each window.

```mermaid
flowchart LR
    S1["1. Corridor<br/>elimination-tree interval query"] --> S2["2. Reconstruct<br/>lazy, bound-guided PLFs"]
    S2 --> S3["3. Contract<br/>build s→t shortcut in rank order"]
    S3 --> S4["4. Extract<br/>Algorithm 6: UNPACKPATHS + COMBINE"]
    S4 --> OUT["Travel-time PLF + path switches + distinct paths"]
```

1. **Corridor** — upward bounds from `s` and `t` identify the arcs that can lie on a shortest path at *some* time of day.
2. **Reconstruct** — exact PLFs are rebuilt only where bounds overlap.
3. **Contract** — the corridor is contracted in rank order into a single `s→t` shortcut with exact expansions.
4. **Extract** — `UNPACKPATHS` recursively unpacks each expansion over its validity interval; `COMBINE` joins the two halves, mapping arrival times back to departure times with inverse arrival-time functions.

`CCH-Interval` builds on the profile: it returns the best departure time inside a window (e.g. "leave between 07:00 and 10:00").

### 4.5 Live traffic updates

```mermaid
sequenceDiagram
    participant UI as Frontend
    participant API as POST /api/traffic/update
    participant E as RoutingEngine
    participant C as customize_cch
    UI->>API: {"arc": 42, "multiplier": 3.0}
    API->>E: update_arc_profile(arc, scaled PLF)
    E->>E: Phase 1 (ordering, CCH topology) is reused
    E->>C: re-run Phase 2 customization
    C-->>E: new expansions + bounds
    E-->>UI: updated stats
    UI->>API: GET /api/route (now reflects the incident)
```

> The current implementation re-customizes the **whole** index. Partial (incremental) customization is listed in the [roadmap](#14-roadmap).

---

## 5. Data model

```mermaid
classDiagram
    class Breakpoint {
        +double departure_time
        +double travel_time
        16 bytes
    }
    class TravelTimeProfile {
        +evaluate(tau) Duration
        +link(g, f)$ TravelTimeProfile
        +merge(f, g)$ MergeResult
        +dominates(a, b)$ bool
        +approximate_bounds(eps) ApproximatedProfile
        +departure_for_arrival(a) Timestamp
        +is_fifo() bool
        +enforce_fifo() TravelTimeProfile
    }
    class TimeDependentGraph {
        +num_nodes()
        +num_arcs()
        +arc(id) profile
        +eval_path(path, tau)
        +update_arc_profile(id, plf)
    }
    class Expansion {
        +ArcId first_arc
        +ArcId second_arc
        +Timestamp start_time
        16 bytes
    }
    class CCHArc {
        +NodeId from
        +NodeId to
        +ArcId orig_arc
        +Duration min_tt
        +Duration max_tt
        +vector~Expansion~ expansions
    }
    class CCHGraph {
        +build(graph, order)$ CCHGraph
        +lower_triangles(edge) vector
        +elim_parent(node) NodeId
    }
    class RoutingEngine {
        +query_ea()
        +query_profile()
        +query_interval()
        +query_dijkstra_baseline()
        +apply_congestion_multiplier()
    }

    TravelTimeProfile "1" *-- "many" Breakpoint
    TimeDependentGraph "1" o-- "many" TravelTimeProfile : one per arc
    CCHArc "1" *-- "many" Expansion
    CCHGraph "1" *-- "many" CCHArc
    RoutingEngine --> TimeDependentGraph
    RoutingEngine --> CCHGraph
```

**Expansion encoding (16 bytes).** An 8-byte timestamp plus two 4-byte arc ids.

| `first_arc` | `second_arc` | Meaning |
| --- | --- | --- |
| original arc id | `INVALID_ARC` | the shortcut equals an original road segment from this time on |
| CCH arc `uw` | CCH arc `wv` | go through lower triangle `[u, w, v]` |

---

## 6. Paper-to-code mapping

| Component | Paper | Implementation |
| --- | --- | --- |
| Periodic PLF (`link`, `merge`, `evaluate`, `is_fifo`, `approximate_bounds`) | §2.1, §2.3 | [`graph/plf.hpp`](backend/include/graph/plf.hpp), [`plf.cpp`](backend/src/graph/plf.cpp) |
| Time-dependent graph, `EVAL` | §2.1 | [`graph/td_graph.hpp`](backend/include/graph/td_graph.hpp) |
| TD-Dijkstra and TD-Profile-Dijkstra (baseline / oracle) | §2.1 | [`algorithms/td_dijkstra.cpp`](backend/src/algorithms/td_dijkstra.cpp), [`td_profile_dijkstra.cpp`](backend/src/algorithms/td_profile_dijkstra.cpp) |
| 16-byte expansions, CCH supergraph, elimination tree | §2.2 | [`cch/cch_graph.hpp`](backend/include/cch/cch_graph.hpp) |
| Node ordering (geographic nested dissection, FlowCutter-style refinement) | §2.2–2.3 | [`cch/contraction_order.cpp`](backend/src/cch/contraction_order.cpp) |
| Precustomization, Algorithm 1 `LowerTriangleRelax`, Algorithm 5 customization | §2.3 | [`cch/cch_customization.cpp`](backend/src/cch/cch_customization.cpp) |
| Algorithms 2–4: `Eval`, `Unpack`, interval `ReconstructTravelTimeFunction` | §2.2–2.3 | [`cch/cch_ops.cpp`](backend/src/cch/cch_ops.cpp) |
| Earliest-arrival query: elimination-tree search spaces, A\*, lazy unpacking | §2.4.1 | [`algorithms/cch_ea.cpp`](backend/src/algorithms/cch_ea.cpp) |
| Profile query, Algorithm 6 `UNPACKPATHS` / `COMBINE`, interval query | §2.4.2 | [`algorithms/cch_profile.cpp`](backend/src/algorithms/cch_profile.cpp) |
| Network ingestion (DIMACS, CSV, OSM JSON, synthetic grid) | — | [`utils/network_loader.cpp`](backend/src/utils/network_loader.cpp) |
| HTTP server and engine facade | — | [`api/`](backend/src/api) |

---

## 7. Quick start

**Requirements:** a C++20 compiler (clang++ or g++), `make`; Go 1.22+ for the API gateway; Node.js 20+ for the frontend.

```bash
# 1. Build and test the C++ routing engine
cd backend
make all
make test            # runs all 24 test executables

# 2. Start the C++ engine on localhost (private worker)
export INTERNAL_API_KEY="dev-internal"
export ADMIN_API_KEY="dev-admin"
./bin/routing_engine --port 8080 --grid 12 12

# 3. Test and start the Go API gateway (new terminal)
cd gateway
go test -race ./...
INTERNAL_API_KEY="dev-internal" ADMIN_API_KEY="dev-admin" \
  CPP_UPSTREAMS="http://127.0.0.1:8080" go run ./cmd/server   # :8090

# 4. Start the frontend pointing to the Go gateway (new terminal)
cd frontend
npm install
NEXT_PUBLIC_API_URL=http://localhost:8090 npm run dev          # :3000
```

**Docker Compose (recommended for multi-user deployment):**

```bash
docker compose up --build      # exposes gateway on :8090; C++ engine & Redis stay on internal network
```

**Load test (1,000 concurrent users):**

```bash
k6 run -e GATEWAY_URL=http://localhost:8090 loadtest/k6_1k_users.js
```

If `clang++` is not available, override the compiler: `make CXX=g++ all test`.

**Server flags**

| Flag | Purpose |
| --- | --- |
| `--port N` | HTTP port (default 8080) |
| `--grid R C` | synthetic R×C city grid |
| `--graph FILE` | native text graph format |
| `--dimacs G.gr [C.co] [P.td]` | 9th DIMACS Challenge graph, optional coordinates and profiles |
| `--csv NODES.csv EDGES.csv` | CSV nodes and edges |
| `--osm FILE.json` | OSM Overpass JSON export |

**Benchmark**

```bash
cd backend
make bin/benchmark_catchup
./bin/benchmark_catchup                              # synthetic grids
./bin/benchmark_catchup --dimacs net.gr net.co       # real DIMACS network
```

> `--dimacs` is a flag of the benchmark/server binaries, not of `make`.

---

## 8. REST API

| Method | Endpoint | Description |
| --- | --- | --- |
| GET | `/api/health` | engine status |
| GET | `/api/stats` | nodes, arcs, CCH edges, expansion count and bytes, Phase 1 and Phase 2 timings |
| GET | `/api/graph` | nodes and arcs of the road network |
| GET | `/api/route?src_lat&src_lon&dst_lat&dst_lon&dep=28800&compare=1` | `CCH-EA` query; `compare=1` also runs TD-Dijkstra |
| GET | `/api/profile?src_lat&src_lon&dst_lat&dst_lon` | 24 h travel-time profile and path switches |
| GET | `/api/interval?...&start=0&end=86400` | best departure time inside a window |
| POST | `/api/traffic/update` | `{"arc": 0, "multiplier": 3.0}` then re-customize |

`dep`, `start` and `end` are seconds since midnight. Coordinates are snapped to the nearest graph node.

```bash
curl "http://localhost:8080/api/route?src_lat=28.61&src_lon=77.21&dst_lat=28.65&dst_lon=77.25&dep=30600&compare=1"
curl -X POST http://localhost:8080/api/traffic/update -d '{"arc":0,"multiplier":3.0}'
```

---

## 9. Loading real road networks

```mermaid
flowchart LR
    D["DIMACS .gr + .co + .td"] --> L
    C["CSV nodes + edges"] --> L
    O["OSM Overpass JSON"] --> L
    G["Synthetic city grid"] --> L
    L["network_loader.cpp"] --> T["TimeDependentGraph"]
    L -.->|"no profile given"| R["Synthetic rush-hour PLFs<br/>(morning ≈08:30, evening ≈18:00)"]
    R --> T
```

| Format | Files | Notes |
| --- | --- | --- |
| **DIMACS** | `.gr` (arcs), `.co` (coordinates), optional `.td` (profiles) | `.td` lines: `u v k t0 d0 t1 d1 …`. Without `.td`, rush-hour profiles are synthesized from the edge weight (`weight_to_seconds = 0.1`, i.e. tenths of a second). |
| **CSV** | `nodes.csv`: `id,lat,lon`; `edges.csv`: `from,to,travel_time_sec` or `from,to,t0:d0;t1:d1;…` | header line optional |
| **OSM** | Overpass JSON (`"elements"` of `node` / `way`) or a simplified `{"nodes": […], "edges": […]}` | |

> **Data caveat.** Public road-network benchmarks (DIMACS, OSM) have **topology but no historical traffic**. Unless you supply your own `.td` / CSV profiles, travel-time functions are synthetic. Results on such data show scaling behaviour, not real-world traffic accuracy.

---

## 10. Frontend

Next.js (App Router) + MapLibre GL.

```mermaid
flowchart LR
    S["SearchBar<br/>geocoding"] --> M["RoutingMap"]
    M --> D["DirectionsPanel<br/>origin, destination, travel mode"]
    D --> CP["CatchupPanel<br/>departure slider, 24 h profile chart, TD-Dijkstra comparison, traffic incident"]
    CP -->|"lib/catchupApi.ts"| B[("C++ backend")]
    Z["ZoomControls, CompassButton, GpsButton, ThemeToggle"] --- M
```

Features: pick origin and destination on the map, scrub the 24-hour departure slider and watch the route and ETA change, inspect the daily travel-time profile and the list of path switches, compare `CCH-EA` against the TD-Dijkstra baseline, and inject a 3× congestion incident to trigger re-customization.

> **How the web demo builds its graphs:**
> - **City-scale trips (≤ ~50 km):** `/api/osm-graph` fetches the local road network from OpenStreetMap via the Overpass API and loads it into the C++ backend.
> - **Intercity trips (> ~50 km):** Rather than downloading an entire regional road network, `/api/osm-graph` queries the public [OSRM](https://project-osrm.org/) API for candidate routes, builds a small corridor graph from those route geometries, and runs CATCHUp on that corridor. (OSRM finds the candidate roads; CATCHUp evaluates the time-dependent profiles and path switches over them.)
> - **Simulated traffic:** For both city and intercity web demos, travel-time functions are **synthetic** 5-breakpoint rush-hour curves (`00:00`, `08:30`, `12:00`, `18:00`, `22:00`) generated in code — not live or historical traffic data.

### Screenshots

These screenshots demonstrate the CATCHUp TD-CCH frontend on a Bengaluru–Chennai (328.5 km) **OSRM-extracted corridor graph with simulated rush-hour traffic profiles**. Scrubbing the departure time updates travel durations and route selection based on the synthetic time-dependent curves. The UI also supports light/dark themes, displays turn-by-turn directions, and identifies the optimal departure time (21:27) with the minimum estimated travel time.

| Dark theme — 04:30 departure (6 hr 8 min) | Light theme — 14:15 departure (6 hr 31 min) | Light theme — 21:25 departure (4 hr 4 min, near optimal) |
| --- | --- | --- |
| ![Dark theme routing at 04:30 departure](docs/img/ui_dark_0430.jpg) | ![Light theme routing at 14:15 departure](docs/img/ui_light_1415.jpg) | ![Light theme routing at 21:25 departure](docs/img/ui_light_2125.jpg) |

---

## 11. Verification and results

### 11.1 Correctness (the strongest result)

| Check | Setup | Result |
| --- | --- | --- |
| Earliest arrival vs TD-Dijkstra | 10,000 random (source, target, time) queries; 20×20, 25×25, 30×30 synthetic grids; nested-dissection and min-degree orderings; `β ∈ {1000, 16, 8}`, `ε ∈ {1, 5}` | **0 mismatches**; the unpacked path re-evaluates to the reported travel time |
| Profile vs TD-Profile-Dijkstra oracle | 120 random queries; exact and `β = 8` approximation | **0 mismatches**, max error ≈ 1e-12 s; path switches re-evaluate correctly |
| DIMACS loader end-to-end | generated 625-node DIMACS graph, 1,500 queries | 0 mismatches |
| Unit and integration tests | 24 test executables (PLF ops, CCH build, customization, unpack, EA, profile, interval, HTTP, live update) | all pass |

### 11.2 Measured on synthetic grids

Single runs on synthetic city grids (rush-hour profiles, 2,000 random queries each). **These graphs are tiny.**

| Grid | Nodes | CCH arcs | Expansions / arc | Arcs with 1 expansion | EA [ms] | TD-Dijkstra [ms] | Customization [s] |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 20×20, ND, β=1000 | 400 | 7,588 | 1.38 | 85.2 % | 0.050 | 0.047 | 0.55 |
| 25×25, min-degree, β=1000 | 625 | 13,328 | 1.46 | 83.2 % | 0.123 | 0.077 | 1.43 |
| 30×30, ND, β=1000 | 900 | 20,340 | 1.55 | 80.4 % | 0.183 | 0.114 | 3.0 |
| 30×30, ND, β=16 | 900 | 20,340 | 1.55 | 80.4 % | 0.230 | 0.119 | 5.8 |
| 30×30, ND, β=8, ε=5 | 900 | 20,340 | 1.56 | 80.4 % | 0.432 | 0.135 | 19.7 |

```mermaid
pie showData
    title Expansions per arc (30x30 grid)
    "Exactly 1 expansion" : 80.4
    "2 or more" : 19.6
```

![Query time on synthetic grids](docs/img/measured_query_time.png)

![Customization time](docs/img/measured_customization.png)

**How to read this honestly**

- On graphs of a few hundred nodes, plain TD-Dijkstra is as fast or faster. A contraction hierarchy pays off when Dijkstra has to explore millions of nodes; the paper reports 3.8 s for TD-Dijkstra versus 5.6 ms for CATCHUp on its 28.5 M-node Europe graph.
- The index stores only expansions and scalar bounds (no per-arc travel-time functions), at about 1.4–1.6 expansions per arc.
- Customization is currently much slower per arc than the paper's implementation. Profiling it on a large graph is the top roadmap item.

### 11.3 Measured on real OSM city graphs

Real OpenStreetMap arterial road networks (`motorway|trunk|primary|secondary|tertiary`, largest connected component, 250 m decimation) from `backend/data/cities/` with **synthetic 5-breakpoint rush-hour profiles**, `β = 1000`, `ε = 1.0 s`, 20 random OD queries each (**0 mismatches** vs TD-Dijkstra):

```bash
./backend/bin/benchmark_catchup --graph backend/data/cities/bengaluru.graph
```

| Graph | Nodes | Arcs | CCH edges | Phase 1 [ms] | Phase 2 [ms] | Index [KB] | Exp / arc | Single-exp | EA [ms] | TD-Dijkstra [ms] | Speed-up |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Bengaluru | 3,741 | 5,974 | 16,194 | 117.45 | 141.64 | 311.41 | 1.06 | 98.49 % | 0.17 | 0.29 | 1.66× |
| Mumbai | 3,438 | 5,203 | 14,426 | 102.84 | 91.33 | 249.47 | 1.05 | 98.77 % | 0.07 | 0.26 | 3.75× |
| New Delhi | 2,934 | 4,373 | 13,180 | 88.04 | 73.92 | 217.31 | 1.00 | 99.95 % | 0.12 | 0.19 | 1.60× |
| Hyderabad | 2,675 | 4,475 | 11,273 | 77.91 | 102.36 | 229.12 | 1.05 | 98.64 % | 0.11 | 0.21 | 1.80× |
| Kolkata | 2,657 | 4,579 | 11,781 | 81.38 | 140.76 | 258.31 | 1.09 | 97.72 % | 0.13 | 0.21 | 1.54× |

*Note: All 30 Indian capital graphs are available in the `data-v1` GitHub Release (keep `backend/data/bengaluru_central.graph` in-repo for quick starts). Download and extract them with:*

```bash
curl -L https://github.com/Viidhyanshu/Space-Efficient-Fast-and-Exact-Routing-in-Time-Dependent-Road-Networks/releases/download/data-v1/india_capital_graphs.tar.gz | tar -xz
```

*Index size counts 16-byte expansions only (smaller than the 342–467 KB input profiles on all five cities). A larger state/national `.osm.pbf` benchmark (100 K+ nodes) remains on the roadmap.*

### 11.4 Reference results from the paper

Hardware: 2× Xeon Gold 6144, 192 GiB RAM, 16 threads; real traffic predictions from PTV and TomTom.

| Instance | Nodes | KaTCH index | CATCHUp index | KaTCH preproc. | CATCHUp preproc. | TD-Dijkstra | CATCHUp query |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Ger06 | 4.7 M | 4.66 GB | 1.06 GB | 169 s | 52 s | 719 ms | 0.72 ms |
| Ger17 | 7.2 M | 42.81 GB | 1.50 GB | 859 s | 142 s | 815 ms | 2.02 ms |
| Eur17 | 25.8 M | 146.97 GB | 5.47 GB | 3,066 s | 747 s | 2,930 ms | 4.92 ms |
| Eur20 | 28.5 M | 239.78 GB | 6.32 GB | 7,149 s | 1,249 s | 3,784 ms | 5.60 ms |

KaTCH could not run queries on Eur17 and Eur20 with 192 GiB of RAM (out of memory).

---

## 12. Differences from the paper and known limitations

Being explicit about where this implementation departs from the paper:

| Area | Paper | This repository |
| --- | --- | --- |
| Node ordering | InertialFlowCutter nested dissection | Geographic inertial bisection with FlowCutter-style refinement; valid, but separators will likely be weaker on real road graphs |
| Query corridor | Elimination-tree *interval* query builds an explicit shortest-path corridor | Elimination-tree ancestor search spaces pruned by `best_upper` and A\* keys; same effect, not the identical algorithm |
| Parallelism | Loop-based and task-based (separator decomposition) | Loop-based, per elimination-tree level |
| Reconstruction buffers | Two reusable buffers to avoid allocations (Fig. 4) | Standard vector allocations |
| Traffic data | Real predictions (PTV, TomTom) | Synthetic rush-hour profiles unless you supply your own |
| Customization speed | ~1,040 s for 129 M CCH arcs (16 cores) | Much slower per arc (see 11.2) |
| Live updates | Listed as future work | Full re-customization on every update |

Other limitations:

- Not yet benchmarked at continental scale; the speed-up claims of the paper are **not** reproduced here.
- **City-scoped web demo (no OSRM in routing path):** The frontend queries one fixed real OSM city graph loaded at startup (default: Bengaluru, or any of the 30 Indian capitals in `backend/data/cities/`) and draws `routeResult.coordinates` returned directly by CATCHUp. Searches outside the loaded city's bounds show a coverage warning and return `400` from the backend.
- **Write endpoints require `ADMIN_API_KEY`:** `POST /api/graph/load` and `POST /api/traffic/update` require `X-API-Key` matching `ADMIN_API_KEY` (401 if missing/wrong) and cap uploads at 10 MB (413). The Next.js `/api/traffic/update` route proxies traffic updates server-side so the browser never sees the key.
- Periodic 24-hour profiles only (no per-weekday switching at runtime).
- One travel-time profile per arc; turn costs and turn restrictions are not modelled.

---

## 13. Project structure

```text
.
├── README.md
├── docker-compose.yml              gateway + private C++ engine + Redis
├── loadtest/k6_1k_users.js         1,000-user k6 load test
├── docs/img/                       charts and screenshots used in this README
├── gateway/                        Go API gateway (stdlib net/http, zero external deps)
│   ├── Dockerfile
│   ├── go.mod
│   ├── cmd/server/main.go          HTTP entrypoint, routing, graceful shutdown
│   └── internal/                   config, proxy, middleware, session, cache, geocode, traffic, metrics
├── backend/
│   ├── Makefile
│   ├── include/                    public headers
│   │   ├── graph/                  plf.hpp, td_graph.hpp
│   │   ├── cch/                    cch_graph, cch_customization, cch_ops, contraction_order
│   │   ├── algorithms/             cch_ea, cch_profile, td_dijkstra, td_profile_dijkstra
│   │   ├── api/                    routing_engine, http_server
│   │   └── utils/                  types, network_loader
│   ├── src/                        implementations + main.cpp
│   ├── tests/                      24 test executables
│   └── bench/benchmark_catchup.cpp
└── frontend/
    └── src/
        ├── app/                    page.tsx, layout, api/geocode, api/osm-graph
        ├── components/             RoutingMap, DirectionsPanel, CatchupPanel, SearchBar, …
        └── lib/catchupApi.ts       typed client for the C++ REST API
```

---

## 14. Roadmap

- [ ] Benchmark on a real 250 K+ node road network and publish the results table (11.3)
- [ ] Profile and speed up customization (allocation churn, full-period linking)
- [ ] Incremental / partial customization for live traffic
- [ ] Task-based parallel customization
- [ ] InertialFlowCutter-quality ordering, multi-threaded for continental graphs
- [ ] OSM PBF ingestion (currently Overpass JSON)
- [ ] PLF-level bound approximation inside the profile contraction stage

---

## 15. References

1. B. Strasser, D. Wagner, T. Zeitz. *Space-Efficient, Fast and Exact Routing in Time-Dependent Road Networks.* Algorithms 14(3):90, 2021. [arXiv:1910.12726](https://arxiv.org/abs/1910.12726)
2. J. Dibbelt, B. Strasser, D. Wagner. *Customizable Contraction Hierarchies.* ACM JEA 21, 2016.
3. G. V. Batz, R. Geisberger, P. Sanders, C. Vetter. *Minimum Time-Dependent Travel Times with Contraction Hierarchies.* ACM JEA 18, 2013.
4. R. Geisberger, P. Sanders, D. Schultes, C. Vetter. *Exact Routing in Large Road Networks Using Contraction Hierarchies.* Transportation Science 46(3), 2012.
5. 9th DIMACS Implementation Challenge: Shortest Paths.

> This is an independent implementation of the algorithm described in the paper. Algorithmic credit belongs to the paper's authors; the original research code is at [github.com/kit-algo/catchup](https://github.com/kit-algo/catchup).
