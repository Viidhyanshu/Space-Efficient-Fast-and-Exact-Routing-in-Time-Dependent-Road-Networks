export interface TimePoint {
  /** Departure time in seconds from midnight [0, 86400) */
  departureTime: number;
  /** Travel time in seconds */
  travelTime: number;
}

export interface RoadNode {
  id: number;
  lat: number;
  lon: number;
  label?: string;
}

export interface RoadArc {
  id: number;
  from: number;
  to: number;
  /** Piecewise linear travel time function breakpoints */
  profile: TimePoint[];
}

export interface EarliestArrivalResult {
  found: boolean;
  sourceNode: number;
  targetNode: number;
  departureTime: number;
  arrivalTime: number;
  travelTime: number;
  /** Unpacked node sequence [s, ..., t] (Algorithm 3) */
  path: number[];
  /** Optional corridor arc IDs from Elimination Tree Interval Query */
  corridorArcIds?: number[];
  /** Query performance metrics (Table 3) */
  metrics: {
    queuePops: number;
    evaluatedTTFs: number;
    executionTimeMs: number;
    algorithm: "CATCHUp" | "TD-Dijkstra";
    mode: "backend" | "demo";
  };
}

export interface PathInterval {
  /** Validity interval [startTime, endTime] in seconds from midnight */
  startTime: number;
  endTime: number;
  /** Unpacked node sequence [s, ..., t] (Algorithm 6: UnpackPaths) */
  path: number[];
  /** Representative travel time at midpoint of interval */
  avgTravelTime: number;
}

export interface ProfileQueryResult {
  found: boolean;
  sourceNode: number;
  targetNode: number;
  /** Reconstructed travel time function f_st over [0, 86400] (Algorithm 4) */
  travelTimeProfile: TimePoint[];
  /** Path switches over the day (Algorithm 6: UnpackPaths) */
  pathIntervals: PathInterval[];
  /** Number of distinct shortest paths */
  distinctPathCount: number;
  metrics: {
    corridorTimeMs: number;
    reconstructTimeMs: number;
    contractTimeMs: number;
    extractTimeMs: number;
    totalTimeMs: number;
    profileBreakpoints: number;
    pathSwitches: number;
    mode: "backend" | "demo";
  };
}

export interface NetworkData {
  nodes: RoadNode[];
  arcs: RoadArc[];
  mode: "backend" | "demo";
}
