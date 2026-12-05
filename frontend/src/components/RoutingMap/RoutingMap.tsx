"use client";

import { useEffect, useRef } from "react";
import L from "leaflet";
import "leaflet/dist/leaflet.css";
import type { LatLon, RoadArc, RoadNode } from "@/types/routing";

export interface RoutingMapProps {
  center?: LatLon;
  zoom?: number;
  theme?: "dark" | "light";
  nodes?: RoadNode[];
  arcs?: RoadArc[];
  sourceNode?: number | null;
  targetNode?: number | null;
  activePath?: number[];
  userLocation?: LatLon | null;
  searchedLocation?: (LatLon & { label?: string }) | null;
  originLocation?: (LatLon & { label?: string }) | null;
  destinationLocation?: (LatLon & { label?: string }) | null;
  onSelectNode?: (nodeId: number) => void;
  onMapClick?: (coords: LatLon) => void;
  onMapReady?: (map: L.Map) => void;
}

const DEFAULT_CENTER: LatLon = { lat: 49.0069, lon: 8.4037 };

export default function RoutingMap({
  center = DEFAULT_CENTER,
  zoom = 13,
  theme = "light",
  nodes = [],
  arcs = [],
  sourceNode = null,
  targetNode = null,
  activePath = [],
  userLocation = null,
  searchedLocation = null,
  originLocation = null,
  destinationLocation = null,
  onSelectNode,
  onMapClick,
  onMapReady,
}: RoutingMapProps) {
  const containerRef = useRef<HTMLDivElement | null>(null);
  const mapRef = useRef<L.Map | null>(null);
  const layerGroupRef = useRef<L.LayerGroup | null>(null);
  const onSelectNodeRef = useRef(onSelectNode);
  onSelectNodeRef.current = onSelectNode;
  const onMapClickRef = useRef(onMapClick);
  onMapClickRef.current = onMapClick;
  const onMapReadyRef = useRef(onMapReady);
  onMapReadyRef.current = onMapReady;

  useEffect(() => {
    if (!containerRef.current || mapRef.current) return;

    const initialCenter = userLocation ?? center;
    const initialZoom = userLocation ? 14 : zoom;

    const map = L.map(containerRef.current, {
      center: [initialCenter.lat, initialCenter.lon],
      zoom: initialZoom,
      zoomControl: false,
    });

    L.tileLayer("https://tile.openstreetmap.org/{z}/{x}/{y}.png", {
      maxZoom: 19,
      attribution:
        '&copy; <a href="https://www.openstreetmap.org/copyright">OpenStreetMap</a> contributors',
    }).addTo(map);

    L.control.scale({ position: "bottomright", metric: true, imperial: false }).addTo(map);

    layerGroupRef.current = L.layerGroup().addTo(map);
    mapRef.current = map;

    map.on("click", (e: L.LeafletMouseEvent) => {
      onMapClickRef.current?.({ lat: e.latlng.lat, lon: e.latlng.lng });
    });

    onMapReadyRef.current?.(map);

    return () => {
      map.remove();
      mapRef.current = null;
      layerGroupRef.current = null;
    };
    // Initialize Leaflet once on mount
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, []);

  useEffect(() => {
    const group = layerGroupRef.current;
    if (!group) return;

    group.clearLayers();

    const nodeById = new Map<number, RoadNode>();
    for (const n of nodes) nodeById.set(n.id, n);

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
        { color: "#64748b", weight: 2.5, opacity: 0.55 }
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

    // Graph nodes
    for (const node of nodes) {
      const isSource = node.id === sourceNode;
      const isTarget = node.id === targetNode;
      const marker = L.circleMarker([node.lat, node.lon], {
        radius: isSource || isTarget ? 8 : 5,
        color: "#ffffff",
        weight: 2,
        fillColor: isSource ? "#10b981" : isTarget ? "#f43f5e" : "#94a3b8",
        fillOpacity: 0.95,
      });
      marker.bindTooltip(node.label ?? `Node ${node.id}`, { direction: "top" });
      marker.on("click", () => onSelectNodeRef.current?.(node.id));
      marker.addTo(group);
    }

    // User GPS location marker
    if (userLocation) {
      L.circleMarker([userLocation.lat, userLocation.lon], {
        radius: 8,
        color: "#ffffff",
        weight: 2.5,
        fillColor: "#3b82f6",
        fillOpacity: 1,
      })
        .bindTooltip("Your location", { direction: "top" })
        .addTo(group);
    }

    // Origin marker
    if (originLocation) {
      L.circleMarker([originLocation.lat, originLocation.lon], {
        radius: 8,
        color: "#ffffff",
        weight: 2.5,
        fillColor: "#10b981",
        fillOpacity: 1,
      })
        .bindTooltip(originLocation.label ?? "Starting point", { direction: "top" })
        .addTo(group);
    }

    // Destination or searched location marker
    const effectivePin = destinationLocation ?? searchedLocation;
    if (effectivePin) {
      L.circleMarker([effectivePin.lat, effectivePin.lon], {
        radius: 9,
        color: "#ffffff",
        weight: 2.5,
        fillColor: "#f43f5e",
        fillOpacity: 1,
      })
        .bindTooltip(effectivePin.label ?? "Destination", { direction: "top" })
        .addTo(group);
    }
  }, [
    nodes,
    arcs,
    sourceNode,
    targetNode,
    activePath,
    userLocation,
    searchedLocation,
    originLocation,
    destinationLocation,
  ]);

  useEffect(() => {
    const map = mapRef.current;
    if (!map || !userLocation) return;
    map.flyTo([userLocation.lat, userLocation.lon], 14, { duration: 0.8 });
  }, [userLocation]);

  useEffect(() => {
    const map = mapRef.current;
    if (!map || !searchedLocation) return;
    map.flyTo([searchedLocation.lat, searchedLocation.lon], 15, { duration: 0.8 });
  }, [searchedLocation]);

  return (
    <div className={`relative w-full h-full ${theme === "dark" ? "map-canvas-dark" : ""}`}>
      <div ref={containerRef} className="w-full h-full z-0" />
    </div>
  );
}
