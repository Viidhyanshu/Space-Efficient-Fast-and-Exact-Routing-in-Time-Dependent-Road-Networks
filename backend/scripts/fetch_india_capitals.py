#!/usr/bin/env python3
"""Download real OSM arterial roads for Indian capitals and convert them
to RouteWise native .graph format (largest connected component, 250m decimation).
"""

import json
import math
import os
import sys
import time
import urllib.parse
import urllib.request

# 28 Indian state capitals + Delhi (NCT) + Chandigarh + Puducherry
CAPITALS = [
    ("amaravati", "Amaravati", 16.5131, 80.5165),
    ("itanagar", "Itanagar", 27.0844, 93.6053),
    ("dispur", "Dispur", 26.1433, 91.7898),
    ("patna", "Patna", 25.5941, 85.1376),
    ("raipur", "Raipur", 21.2514, 81.6296),
    ("panaji", "Panaji", 15.4909, 73.8278),
    ("gandhinagar", "Gandhinagar", 23.2156, 72.6369),
    ("chandigarh", "Chandigarh", 30.7333, 76.7794),
    ("shimla", "Shimla", 31.1048, 77.1734),
    ("ranchi", "Ranchi", 23.3441, 85.3096),
    ("bengaluru", "Bengaluru", 12.9716, 77.5946),
    ("thiruvananthapuram", "Thiruvananthapuram", 8.5241, 76.9366),
    ("bhopal", "Bhopal", 23.2599, 77.4126),
    ("mumbai", "Mumbai", 19.0760, 72.8777),
    ("imphal", "Imphal", 24.8170, 93.9368),
    ("shillong", "Shillong", 25.5788, 91.8933),
    ("aizawl", "Aizawl", 23.7271, 92.7176),
    ("kohima", "Kohima", 25.6751, 94.1086),
    ("bhubaneswar", "Bhubaneswar", 20.2961, 85.8245),
    ("jaipur", "Jaipur", 26.9124, 75.7873),
    ("gangtok", "Gangtok", 27.3389, 88.6065),
    ("chennai", "Chennai", 13.0827, 80.2707),
    ("hyderabad", "Hyderabad", 17.3850, 78.4867),
    ("agartala", "Agartala", 23.8315, 91.2868),
    ("lucknow", "Lucknow", 26.8467, 80.9462),
    ("dehradun", "Dehradun", 30.3165, 78.0322),
    ("kolkata", "Kolkata", 22.5726, 88.3639),
    ("delhi", "New Delhi", 28.6139, 77.2090),
    ("srinagar", "Srinagar", 34.0837, 74.7973),
    ("puducherry", "Puducherry", 11.9416, 79.8083),
]

OVERPASS_ENDPOINTS = [
    "https://maps.mail.ru/osm/tools/overpass/api/interpreter",
    "https://overpass-api.de/api/interpreter",
    "https://overpass.kumi.systems/api/interpreter",
]

HALF_LAT = 0.035  # ~7.8 km N-S box
HALF_LON = 0.045  # ~9.0 km E-W box


def haversine(lat1, lon1, lat2, lon2):
    r = math.radians
    dl, dn = r(lat2 - lat1), r(lon2 - lon1)
    a = math.sin(dl / 2) ** 2 + math.cos(r(lat1)) * math.cos(r(lat2)) * math.sin(dn / 2) ** 2
    return 6371000.0 * 2 * math.atan2(math.sqrt(a), math.sqrt(1 - a))


def speed_for(hw):
    if hw in ("motorway", "motorway_link"):
        return 22.0
    if hw in ("trunk", "trunk_link"):
        return 18.0
    if hw in ("primary", "primary_link"):
        return 15.0
    if hw in ("secondary", "secondary_link"):
        return 12.5
    return 10.0


def fetch_overpass(south, west, north, east):
    query = (
        f'[out:json][timeout:25];'
        f'(way["highway"~"motorway|trunk|primary|secondary|tertiary"]'
        f'({south:.4f},{west:.4f},{north:.4f},{east:.4f});>;);out body;'
    )
    body = urllib.parse.urlencode({"data": query}).encode("utf-8")
    headers = {
        "Content-Type": "application/x-www-form-urlencoded",
        "User-Agent": "RouteWise-CATCHUp/1.0",
        "Accept": "application/json",
    }
    for attempt in range(2):
        for ep in OVERPASS_ENDPOINTS:
            try:
                req = urllib.request.Request(ep, data=body, headers=headers, method="POST")
                with urllib.request.urlopen(req, timeout=30) as resp:
                    raw = resp.read().decode("utf-8", errors="ignore")
                if not raw.lstrip().startswith("{"):
                    continue
                data = json.loads(raw)
                if data.get("elements"):
                    return data
            except Exception:
                continue
        time.sleep(2 + attempt * 2)
    return None


def convert_to_graph(data, out_path):
    nodes = {}
    ways = []
    for el in data.get("elements", []):
        if el["type"] == "node":
            nodes[el["id"]] = (el["lat"], el["lon"])
        elif el["type"] == "way" and len(el.get("nodes", [])) >= 2:
            ways.append(el)

    adj = {}
    for w in ways:
        ns = w["nodes"]
        for i in range(len(ns) - 1):
            u, v = ns[i], ns[i + 1]
            if u != v and u in nodes and v in nodes:
                adj.setdefault(u, []).append(v)
                adj.setdefault(v, []).append(u)

    visited = set()
    best = []
    for s in adj:
        if s in visited:
            continue
        comp, stack = [], [s]
        visited.add(s)
        while stack:
            cur = stack.pop()
            comp.append(cur)
            for nxt in adj.get(cur, []):
                if nxt not in visited:
                    visited.add(nxt)
                    stack.append(nxt)
        if len(comp) > len(best):
            best = comp

    if len(best) < 2:
        return None

    best_set = set(best)
    kept_ways = []
    kept_set = set()
    for w in ways:
        filt = []
        last = None
        ns = w["nodes"]
        for i, nid in enumerate(ns):
            if nid not in best_set:
                continue
            c = nodes[nid]
            deg = len(adj.get(nid, []))
            if (
                i == 0
                or i == len(ns) - 1
                or deg != 2
                or last is None
                or haversine(last[0], last[1], c[0], c[1]) >= 250.0
            ):
                filt.append(nid)
                kept_set.add(nid)
                last = c
        if len(filt) >= 2:
            kept_ways.append((filt, w.get("tags", {})))

    kept_nodes = list(kept_set)
    id_map = {oid: idx for idx, oid in enumerate(kept_nodes)}

    arcs = []
    seen = set()

    def push_arc(u, v, uc, vc, speed, factor):
        if (u, v) in seen:
            return
        seen.add((u, v))
        dist = max(5.0, haversine(uc[0], uc[1], vc[0], vc[1]))
        ff = dist / speed
        d0 = f"{ff:.2f}"
        dM = f"{ff * (1.0 + 0.65 * factor):.2f}"
        dMid = f"{ff * 1.1:.2f}"
        dE = f"{ff * (1.0 + 0.85 * factor):.2f}"
        arcs.append(f"{u} {v} 5 0 {d0} 30600 {dM} 43200 {dMid} 64800 {dE} 79200 {d0}")

    for ns, tags in kept_ways:
        hw = tags.get("highway", "")
        sp = speed_for(hw)
        oneway = tags.get("oneway") == "yes" or hw == "motorway" or hw.endswith("_link")
        fac = 1.2 if hw in ("motorway", "trunk", "primary") else 0.7
        for i in range(len(ns) - 1):
            u, v = id_map[ns[i]], id_map[ns[i + 1]]
            if u == v:
                continue
            uc, vc = nodes[ns[i]], nodes[ns[i + 1]]
            push_arc(u, v, uc, vc, sp, fac)
            if not oneway:
                push_arc(v, u, vc, uc, sp, fac)

    os.makedirs(os.path.dirname(out_path), exist_ok=True)
    with open(out_path, "w") as out:
        out.write(f"{len(kept_nodes)} {len(arcs)}\n")
        for idx, oid in enumerate(kept_nodes):
            lat, lon = nodes[oid]
            out.write(f"{idx} {lat:.6f} {lon:.6f}\n")
        for a in arcs:
            out.write(a + "\n")

    lats = [nodes[oid][0] for oid in kept_nodes]
    lons = [nodes[oid][1] for oid in kept_nodes]
    return {
        "nodes": len(kept_nodes),
        "arcs": len(arcs),
        "size_bytes": os.path.getsize(out_path),
        "bounds": {
            "min_lat": round(min(lats), 6),
            "max_lat": round(max(lats), 6),
            "min_lon": round(min(lons), 6),
            "max_lon": round(max(lons), 6),
        },
    }


def main():
    out_dir = os.path.join("backend", "data", "cities")
    os.makedirs(out_dir, exist_ok=True)
    manifest_path = os.path.join(out_dir, "manifest.json")
    manifest = {}
    if os.path.exists(manifest_path):
        try:
            manifest = json.load(open(manifest_path))
        except Exception:
            manifest = {}

    failed = []
    for slug, name, lat, lon in CAPITALS:
        out_path = os.path.join(out_dir, f"{slug}.graph")
        if os.path.exists(out_path) and os.path.getsize(out_path) > 0 and slug in manifest:
            print(f"[skip] {name} already downloaded ({manifest[slug]['nodes']} nodes)", flush=True)
            continue

        s, w, n, e = lat - HALF_LAT, lon - HALF_LON, lat + HALF_LAT, lon + HALF_LON
        print(f"[fetch] {name} ({s:.4f},{w:.4f},{n:.4f},{e:.4f}) ...", flush=True)
        data = fetch_overpass(s, w, n, e)
        if not data:
            print(f"[fail] {name}", flush=True)
            failed.append(name)
            continue

        info = convert_to_graph(data, out_path)
        if not info:
            print(f"[fail] {name} (component too small)", flush=True)
            failed.append(name)
            continue

        manifest[slug] = {
            "name": name,
            "file": f"{slug}.graph",
            "center": {"lat": lat, "lon": lon},
            **info,
        }
        with open(manifest_path, "w") as mf:
            json.dump(manifest, mf, indent=2, sort_keys=True)

        print(
            f"[ok] {name}: {info['nodes']} nodes, {info['arcs']} arcs, "
            f"{info['size_bytes'] // 1024} KB",
            flush=True,
        )
        time.sleep(1.0)

    print(f"\nDone: {len(manifest)}/{len(CAPITALS)} capitals saved to {out_dir}")
    if failed:
        print("Failed:", ", ".join(failed))
        sys.exit(1)


if __name__ == "__main__":
    main()
