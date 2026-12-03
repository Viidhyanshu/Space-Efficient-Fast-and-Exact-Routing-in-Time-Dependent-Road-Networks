"use client";

import { useEffect, useRef } from "react";
import L from "leaflet";
import "leaflet/dist/leaflet.css";
import type { LatLon, RoadArc, RoadNode } from "@/types/routing";
import MapLegend from "./MapLegend";

export interface RoutingMapProps {
  center?: LatLon;
  zoom?: number;
  nodes?: RoadNode[];
  arcs?: RoadArc[];
  sourceNode?: number | null;
  targetNode?: number | null;
  activePath?: number[];
  userLocation?: LatLon | null;
  onSelectNode?: (nodeId: number) => void;
}

const DEFAULT_CENTER: LatLon = { lat: 49.0069, lon: 8.4037 };

export default function RoutingMap({
  center = DEFAULT_CENTER,
  zoom = 13,
  nodes = [],
  arcs = [],
  sourceNode = null,
  targetNode = null,
  activePath = [],
  userLocation = null,
  onSelectNode,
}: RoutingMapProps) {
  const containerRef = useRef<HTMLDivElement | null>(null);
  const mapRef = useRef<L.Map | null>(null);
  const layerGroupRef = useRef<L.LayerGroup | null>(null);

  useEffect(() => {
    if (!containerRef.current || mapRef.current) return;

    const map = L.map(containerRef.current, {
      center: [center.lat, center.lon],
      zoom,
      zoomControl: true,
    });

    L.tileLayer("https://tile.openstreetmap.org/{z}/{x}/{y}.png", {
      attribution: '&copy; <a href="https://www.openstreetmap.org/copyright">OpenStreetMap</a> contributors',
      maxZoom: 19,
      className: "map-tiles-dark",
    }).addTo(map);

    layerGroupRef.current = L.layerGroup().addTo(map);
    mapRef.current = map;

    return () => {
      map.remove();
      mapRef.current = null;
      layerGroupRef.current = null;
    };
  }, [center.lat, center.lon, zoom]);

  useEffect(() => {
    const group = layerGroupRef.current;
    if (!group) return;

    group.clearLayers();

    const nodeById = new Map<number, RoadNode>();
    for (const node of nodes) {
      nodeById.set(node.id, node);
    }

    // Road network arcs
    for (const arc of arcs) {
      if (arc.from > arc.to) continue;
      const u = nodeById.get(arc.from);
      const v = nodeById.get(arc.to);
      if (!u || !v) continue;

      L.polyline(
        [
          [u.lat, u.lon],
          [v.lat, v.lon],
        ],
        {
          color: "#64748b",
          weight: 2.5,
          opacity: 0.5,
        }
      ).addTo(group);
    }

    // Active shortest path
    if (activePath.length >= 2) {
      const latlngs: [number, number][] = [];
      for (const id of activePath) {
        const n = nodeById.get(id);
        if (n) latlngs.push([n.lat, n.lon]);
      }
      if (latlngs.length >= 2) {
        L.polyline(latlngs, {
          color: "#38bdf8",
          weight: 5,
          opacity: 0.95,
        }).addTo(group);
      }
    }

    // User GPS location
    if (userLocation) {
      L.circleMarker([userLocation.lat, userLocation.lon], {
        radius: 8,
        color: "#ffffff",
        weight: 2.5,
        fillColor: "#3b82f6",
        fillOpacity: 1,
      })
        .bindTooltip("Your Location", { direction: "top" })
        .addTo(group);
    }

    // Graph nodes
    for (const node of nodes) {
      const isSource = node.id === sourceNode;
      const isTarget = node.id === targetNode;

      const marker = L.circleMarker([node.lat, node.lon], {
        radius: isSource || isTarget ? 9 : 5,
        color: isSource || isTarget ? "#ffffff" : "#0f172a",
        weight: isSource || isTarget ? 2.5 : 1.5,
        fillColor: isSource ? "#10b981" : isTarget ? "#f43f5e" : "#94a3b8",
        fillOpacity: 0.95,
      });

      marker.bindTooltip(node.label ?? `Node ${node.id}`, { direction: "top" });
      if (onSelectNode) {
        marker.on("click", () => onSelectNode(node.id));
      }
      marker.addTo(group);
    }
  }, [nodes, arcs, sourceNode, targetNode, activePath, userLocation, onSelectNode]);

  return (
    <div className="relative w-full h-full min-h-[500px] rounded-xl overflow-hidden border border-slate-800 bg-slate-950">
      <div ref={containerRef} className="w-full h-full" />
      <MapLegend />
    </div>
  );
}
