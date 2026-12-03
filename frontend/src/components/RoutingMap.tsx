"use client";

import { useEffect, useRef } from "react";
import L from "leaflet";
import "leaflet/dist/leaflet.css";
import type { RoadArc, RoadNode } from "@/types/routing";
import { evaluatePLF } from "@/lib/demoNetwork";

interface RoutingMapProps {
  nodes: RoadNode[];
  arcs: RoadArc[];
  sourceNode: number | null;
  targetNode: number | null;
  activePath: number[];
  corridorArcIds?: number[];
  departureTime: number;
  userLocation: { lat: number; lon: number } | null;
  selectionMode: "source" | "target";
  onSelectNode: (nodeId: number) => void;
}

function getCongestionColor(arc: RoadArc, departureTime: number): string {
  if (arc.profile.length === 0) return "#64748b";
  const minTT = Math.min(...arc.profile.map((p) => p.travelTime));
  const currTT = evaluatePLF(arc.profile, departureTime);
  const ratio = minTT > 0 ? currTT / minTT : 1;

  if (ratio >= 2.0) return "#ef4444"; // Heavy congestion
  if (ratio >= 1.4) return "#f59e0b"; // Moderate congestion
  return "#22c55e"; // Free-flow
}

export default function RoutingMap({
  nodes,
  arcs,
  sourceNode,
  targetNode,
  activePath,
  corridorArcIds = [],
  departureTime,
  userLocation,
  selectionMode,
  onSelectNode,
}: RoutingMapProps) {
  const mapContainerRef = useRef<HTMLDivElement | null>(null);
  const mapRef = useRef<L.Map | null>(null);
  const layersRef = useRef<L.LayerGroup | null>(null);

  // Initialize Leaflet map once
  useEffect(() => {
    if (!mapContainerRef.current || mapRef.current) return;

    const map = L.map(mapContainerRef.current, {
      center: [49.0069, 8.4037],
      zoom: 13,
      zoomControl: true,
    });

    L.tileLayer("https://{s}.basemaps.cartocdn.com/dark_all/{z}/{x}/{y}{r}.png", {
      attribution: '&copy; <a href="https://www.openstreetmap.org/copyright">OSM</a> &copy; CARTO',
      maxZoom: 19,
    }).addTo(map);

    const group = L.layerGroup().addTo(map);
    mapRef.current = map;
    layersRef.current = group;

    return () => {
      map.remove();
      mapRef.current = null;
      layersRef.current = null;
    };
  }, []);

  // Re-render network arcs, corridor, active path, nodes, and user GPS marker
  useEffect(() => {
    const map = mapRef.current;
    const group = layersRef.current;
    if (!map || !group) return;

    group.clearLayers();

    const nodeById = new Map<number, RoadNode>();
    for (const n of nodes) nodeById.set(n.id, n);

    const corridorSet = new Set(corridorArcIds);
    const pathEdges = new Set<string>();
    for (let i = 0; i + 1 < activePath.length; i++) {
      pathEdges.add(`${activePath[i]}-${activePath[i + 1]}`);
    }

    // 1. Base road network arcs colored by time-dependent congestion
    for (const arc of arcs) {
      if (arc.from > arc.to) continue; // Draw undirected pair once for clean base layer
      const u = nodeById.get(arc.from);
      const v = nodeById.get(arc.to);
      if (!u || !v) continue;

      const isCorridor = corridorSet.has(arc.id);
      const color = getCongestionColor(arc, departureTime);

      L.polyline(
        [
          [u.lat, u.lon],
          [v.lat, v.lon],
        ],
        {
          color: isCorridor ? "#a855f7" : color,
          weight: isCorridor ? 5 : 3,
          opacity: isCorridor ? 0.75 : 0.45,
        }
      ).addTo(group);
    }

    // 2. Active unpacked shortest path (Algorithm 3)
    if (activePath.length >= 2) {
      const latlngs: [number, number][] = [];
      for (const id of activePath) {
        const node = nodeById.get(id);
        if (node) latlngs.push([node.lat, node.lon]);
      }

      if (latlngs.length >= 2) {
        // Outer glow
        L.polyline(latlngs, {
          color: "#38bdf8",
          weight: 9,
          opacity: 0.35,
        }).addTo(group);

        // Core route line
        L.polyline(latlngs, {
          color: "#38bdf8",
          weight: 4.5,
          opacity: 1,
        }).addTo(group);
      }
    }

    // 3. User GPS location + dashed snap line to sourceNode
    if (userLocation) {
      L.circleMarker([userLocation.lat, userLocation.lon], {
        radius: 8,
        color: "#ffffff",
        weight: 2.5,
        fillColor: "#3b82f6",
        fillOpacity: 1,
      })
        .bindTooltip("Your GPS Location", { direction: "top" })
        .addTo(group);

      if (sourceNode !== null) {
        const snapped = nodeById.get(sourceNode);
        if (snapped) {
          L.polyline(
            [
              [userLocation.lat, userLocation.lon],
              [snapped.lat, snapped.lon],
            ],
            {
              color: "#60a5fa",
              weight: 2,
              dashArray: "6 6",
              opacity: 0.85,
            }
          ).addTo(group);
        }
      }
    }

    // 4. Interactive graph nodes (intersections)
    for (const node of nodes) {
      const isSource = node.id === sourceNode;
      const isTarget = node.id === targetNode;
      const inPath = activePath.includes(node.id);

      const marker = L.circleMarker([node.lat, node.lon], {
        radius: isSource || isTarget ? 9 : inPath ? 6 : 5,
        color: isSource ? "#ffffff" : isTarget ? "#ffffff" : "#0f172a",
        weight: isSource || isTarget ? 2.5 : 1.5,
        fillColor: isSource
          ? "#10b981"
          : isTarget
          ? "#f43f5e"
          : inPath
          ? "#38bdf8"
          : "#94a3b8",
        fillOpacity: 0.95,
      });

      const roleTag = isSource ? " (Source s)" : isTarget ? " (Target t)" : "";
      marker.bindTooltip(
        `${node.label ?? `Node ${node.id}`}${roleTag} — Click to set as ${selectionMode}`,
        { direction: "top" }
      );
      marker.on("click", () => onSelectNode(node.id));
      marker.addTo(group);
    }
  }, [
    nodes,
    arcs,
    sourceNode,
    targetNode,
    activePath,
    corridorArcIds,
    departureTime,
    userLocation,
    selectionMode,
    onSelectNode,
  ]);

  return (
    <div className="relative w-full h-full min-h-[420px] rounded-xl overflow-hidden border border-slate-800 bg-slate-950">
      <div ref={mapContainerRef} className="w-full h-full" />

      {/* Map Legend */}
      <div className="absolute bottom-4 left-4 z-[1000] bg-slate-900/90 backdrop-blur border border-slate-700/80 rounded-lg px-3 py-2 text-xs text-slate-200 flex flex-wrap gap-3 shadow-lg">
        <span className="flex items-center gap-1.5">
          <span className="w-2.5 h-2.5 rounded-full bg-emerald-500 inline-block" /> Source (s)
        </span>
        <span className="flex items-center gap-1.5">
          <span className="w-2.5 h-2.5 rounded-full bg-rose-500 inline-block" /> Target (t)
        </span>
        <span className="flex items-center gap-1.5">
          <span className="w-3 h-1 bg-sky-400 inline-block rounded" /> Shortest Path
        </span>
        <span className="flex items-center gap-1.5">
          <span className="w-2.5 h-2.5 rounded-full bg-green-500 inline-block" /> Free Flow
        </span>
        <span className="flex items-center gap-1.5">
          <span className="w-2.5 h-2.5 rounded-full bg-amber-500 inline-block" /> Moderate
        </span>
        <span className="flex items-center gap-1.5">
          <span className="w-2.5 h-2.5 rounded-full bg-red-500 inline-block" /> Rush Hour
        </span>
      </div>
    </div>
  );
}
