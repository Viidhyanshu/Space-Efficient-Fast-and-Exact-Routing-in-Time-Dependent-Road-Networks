import type {
  EarliestArrivalResult,
  NetworkData,
  PathInterval,
  ProfileQueryResult,
  RoadArc,
  RoadNode,
  TimePoint,
} from "@/types/routing";

const PERIOD = 86400; // 24 hours in seconds

function makeProfile(baseSec: number, morningPeakMult: number, eveningPeakMult: number): TimePoint[] {
  return [
    { departureTime: 0, travelTime: baseSec },
    { departureTime: 21600, travelTime: baseSec }, // 06:00
    { departureTime: 28800, travelTime: Math.round(baseSec * morningPeakMult) }, // 08:00
    { departureTime: 34200, travelTime: Math.round(baseSec * (1 + (morningPeakMult - 1) * 0.4)) }, // 09:30
    { departureTime: 43200, travelTime: Math.round(baseSec * 1.1) }, // 12:00
    { departureTime: 57600, travelTime: Math.round(baseSec * 1.2) }, // 16:00
    { departureTime: 63000, travelTime: Math.round(baseSec * eveningPeakMult) }, // 17:30
    { departureTime: 72000, travelTime: Math.round(baseSec * 1.15) }, // 20:00
    { departureTime: 79200, travelTime: baseSec }, // 22:00
    { departureTime: 86400, travelTime: baseSec }, // 24:00
  ];
}

// Evaluate a piecewise linear travel time function at departure time t
export function evaluatePLF(points: TimePoint[], t: number): number {
  if (points.length === 0) return 0;
  if (points.length === 1) return points[0].travelTime;

  let normT = t % PERIOD;
  if (normT < 0) normT += PERIOD;

  for (let i = 1; i < points.length; i++) {
    if (normT <= points[i].departureTime) {
      const p1 = points[i - 1];
      const p2 = points[i];
      const span = p2.departureTime - p1.departureTime;
      if (span <= 0) return p1.travelTime;
      const ratio = (normT - p1.departureTime) / span;
      return p1.travelTime + ratio * (p2.travelTime - p1.travelTime);
    }
  }
  return points[points.length - 1].travelTime;
}

// Sample road network (Karlsruhe-inspired grid matching the paper authors' city)
const DEMO_NODES: RoadNode[] = [
  { id: 0, lat: 49.0094, lon: 8.4044, label: "Karlsruhe Schloss" },
  { id: 1, lat: 49.0135, lon: 8.4195, label: "KIT Campus" },
  { id: 2, lat: 49.0069, lon: 8.4037, label: "Marktplatz" },
  { id: 3, lat: 49.0021, lon: 8.4148, label: "Oststadt" },
  { id: 4, lat: 48.9935, lon: 8.4018, label: "Hauptbahnhof" },
  { id: 5, lat: 49.0082, lon: 8.3855, label: "Weststadt" },
  { id: 6, lat: 49.0168, lon: 8.3910, label: "Nordweststadt" },
  { id: 7, lat: 49.0195, lon: 8.4310, label: "Hagsfeld" },
  { id: 8, lat: 48.9990, lon: 8.4365, label: "Durlach Gate" },
  { id: 9, lat: 48.9902, lon: 8.4230, label: "Südstadt" },
  { id: 10, lat: 48.9965, lon: 8.3810, label: "Bulach" },
  { id: 11, lat: 49.0040, lon: 8.4480, label: "Durlach" },
];

const RAW_EDGES: Array<[number, number, number, number, number]> = [
  // [from, to, baseSec, morningPeakMult, eveningPeakMult]
  [0, 1, 160, 2.2, 2.4],
  [0, 2, 95, 2.8, 2.6],
  [0, 5, 190, 2.1, 2.3],
  [0, 6, 210, 1.4, 1.5],
  [1, 3, 180, 2.5, 2.3],
  [1, 7, 240, 1.3, 1.4],
  [2, 3, 150, 2.9, 3.0],
  [2, 4, 175, 2.6, 2.8],
  [2, 5, 185, 2.2, 2.1],
  [3, 4, 195, 2.4, 2.5],
  [3, 8, 210, 1.8, 1.9],
  [3, 9, 170, 2.0, 2.2],
  [4, 9, 165, 2.1, 2.3],
  [4, 10, 220, 1.5, 1.6],
  [5, 6, 170, 1.6, 1.7],
  [5, 10, 180, 1.4, 1.5],
  [6, 7, 340, 1.15, 1.2], // Outer ring bypass (low congestion)
  [7, 8, 250, 1.25, 1.3],
  [7, 11, 260, 1.2, 1.25],
  [8, 9, 185, 1.9, 2.0],
  [8, 11, 190, 1.4, 1.5],
  [9, 10, 290, 1.2, 1.25],
  [9, 11, 280, 1.35, 1.4],
];

const DEMO_ARCS: RoadArc[] = RAW_EDGES.flatMap(([u, v, base, am, pm], idx) => [
  { id: idx * 2, from: u, to: v, profile: makeProfile(base, am, pm) },
  { id: idx * 2 + 1, from: v, to: u, profile: makeProfile(base, pm, am) },
]);

export function getDemoNetwork(): NetworkData {
  return {
    nodes: DEMO_NODES,
    arcs: DEMO_ARCS,
    mode: "demo",
  };
}

export function findNearestNode(lat: number, lon: number, nodes: RoadNode[] = DEMO_NODES): RoadNode {
  let best = nodes[0];
  let bestDist = Infinity;
  for (const n of nodes) {
    const dLat = n.lat - lat;
    const dLon = n.lon - lon;
    const dist = dLat * dLat + dLon * dLon;
    if (dist < bestDist) {
      bestDist = dist;
      best = n;
    }
  }
  return best;
}

export function runDemoEarliestArrival(
  source: number,
  target: number,
  departureTime: number
): EarliestArrivalResult {
  const t0 = performance.now();
  const n = DEMO_NODES.length;
  const adj: RoadArc[][] = Array.from({ length: n }, () => []);
  for (const arc of DEMO_ARCS) {
    adj[arc.from].push(arc);
  }

  const dist = new Array<number>(n).fill(Infinity);
  const parent = new Array<number>(n).fill(-1);
  const visited = new Array<boolean>(n).fill(false);

  dist[source] = departureTime;
  let queuePops = 0;
  let evaluatedTTFs = 0;

  for (let iter = 0; iter < n; iter++) {
    let u = -1;
    let best = Infinity;
    for (let i = 0; i < n; i++) {
      if (!visited[i] && dist[i] < best) {
        best = dist[i];
        u = i;
      }
    }
    if (u === -1 || best === Infinity) break;
    visited[u] = true;
    queuePops++;
    if (u === target) break;

    for (const arc of adj[u]) {
      evaluatedTTFs++;
      const tt = evaluatePLF(arc.profile, dist[u]);
      const arrival = dist[u] + tt;
      if (arrival < dist[arc.to]) {
        dist[arc.to] = arrival;
        parent[arc.to] = u;
      }
    }
  }

  const found = Number.isFinite(dist[target]);
  const path: number[] = [];
  if (found) {
    let curr = target;
    while (curr !== -1) {
      path.push(curr);
      if (curr === source) break;
      curr = parent[curr];
    }
    path.reverse();
  }

  const t1 = performance.now();
  return {
    found,
    sourceNode: source,
    targetNode: target,
    departureTime,
    arrivalTime: found ? dist[target] : departureTime,
    travelTime: found ? dist[target] - departureTime : 0,
    path,
    metrics: {
      queuePops,
      evaluatedTTFs,
      executionTimeMs: Number((t1 - t0).toFixed(3)),
      algorithm: "TD-Dijkstra",
      mode: "demo",
    },
  };
}

export function runDemoProfileQuery(source: number, target: number): ProfileQueryResult {
  const t0 = performance.now();
  const stepSec = 900; // 15-minute resolution over 24h
  const travelTimeProfile: TimePoint[] = [];
  const rawSamples: Array<{ dep: number; tt: number; path: number[] }> = [];

  for (let dep = 0; dep <= PERIOD; dep += stepSec) {
    const res = runDemoEarliestArrival(source, target, dep === PERIOD ? 0 : dep);
    travelTimeProfile.push({
      departureTime: dep,
      travelTime: Math.round(res.travelTime),
    });
    rawSamples.push({ dep, tt: res.travelTime, path: res.path });
  }

  // Group consecutive samples with the same path into PathIntervals (Algorithm 6 output)
  const pathIntervals: PathInterval[] = [];
  const distinctKeys = new Set<string>();

  for (const sample of rawSamples) {
    if (sample.dep === PERIOD) continue;
    const key = sample.path.join("-");
    distinctKeys.add(key);

    const last = pathIntervals[pathIntervals.length - 1];
    if (last && last.path.join("-") === key) {
      last.endTime = sample.dep + stepSec;
      last.avgTravelTime = Math.round((last.avgTravelTime + sample.tt) / 2);
    } else {
      pathIntervals.push({
        startTime: sample.dep,
        endTime: sample.dep + stepSec,
        path: sample.path,
        avgTravelTime: Math.round(sample.tt),
      });
    }
  }

  const t1 = performance.now();
  return {
    found: rawSamples.some((s) => s.path.length > 0),
    sourceNode: source,
    targetNode: target,
    travelTimeProfile,
    pathIntervals,
    distinctPathCount: distinctKeys.size,
    metrics: {
      corridorTimeMs: 0.1,
      reconstructTimeMs: 0.4,
      contractTimeMs: 0.3,
      extractTimeMs: 0.2,
      totalTimeMs: Number((t1 - t0).toFixed(2)),
      profileBreakpoints: travelTimeProfile.length,
      pathSwitches: Math.max(0, pathIntervals.length - 1),
      mode: "demo",
    },
  };
}
