"use client";

import { useEffect, useRef } from "react";
import {
  Map as MapLibreMap,
  NavigationControl,
  setWorkerUrl,
  type GeoJSONSource,
} from "maplibre-gl";
import "maplibre-gl/dist/maplibre-gl.css";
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
const OPENFREEMAP_DARK_STYLE = "https://tiles.openfreemap.org/styles/dark";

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
  const mapRef = useRef<MapLibreMap | null>(null);
  const loadedRef = useRef<boolean>(false);
  const onSelectNodeRef = useRef(onSelectNode);
  onSelectNodeRef.current = onSelectNode;

  const dataRef = useRef({ nodes, arcs, sourceNode, targetNode, activePath, userLocation });
  dataRef.current = { nodes, arcs, sourceNode, targetNode, activePath, userLocation };

  const syncLayers = () => {
    const map = mapRef.current;
    if (!map || !loadedRef.current) return;

    const { nodes: curNodes, arcs: curArcs, sourceNode: s, targetNode: t, activePath: path, userLocation: gps } =
      dataRef.current;

    const nodeById = new Map<number, RoadNode>();
    for (const n of curNodes) nodeById.set(n.id, n);

    const arcFeatures: GeoJSON.Feature<GeoJSON.LineString>[] = [];
    for (const arc of curArcs) {
      if (arc.from > arc.to) continue;
      const u = nodeById.get(arc.from);
      const v = nodeById.get(arc.to);
      if (!u || !v) continue;
      arcFeatures.push({
        type: "Feature",
        properties: { id: arc.id },
        geometry: {
          type: "LineString",
          coordinates: [
            [u.lon, u.lat],
            [v.lon, v.lat],
          ],
        },
      });
    }

    const pathCoords: [number, number][] = [];
    for (const id of path) {
      const n = nodeById.get(id);
      if (n) pathCoords.push([n.lon, n.lat]);
    }

    const nodeFeatures: GeoJSON.Feature<GeoJSON.Point>[] = curNodes.map((n) => ({
      type: "Feature",
      properties: {
        id: n.id,
        label: n.label ?? `Node ${n.id}`,
        role: n.id === s ? "source" : n.id === t ? "target" : "node",
      },
      geometry: {
        type: "Point",
        coordinates: [n.lon, n.lat],
      },
    }));

    const gpsFeatures: GeoJSON.Feature<GeoJSON.Point>[] = gps
      ? [
          {
            type: "Feature",
            properties: {},
            geometry: { type: "Point", coordinates: [gps.lon, gps.lat] },
          },
        ]
      : [];

    (map.getSource("network-arcs") as GeoJSONSource | undefined)?.setData({
      type: "FeatureCollection",
      features: arcFeatures,
    });

    (map.getSource("active-path") as GeoJSONSource | undefined)?.setData({
      type: "FeatureCollection",
      features:
        pathCoords.length >= 2
          ? [{ type: "Feature", properties: {}, geometry: { type: "LineString", coordinates: pathCoords } }]
          : [],
    });

    (map.getSource("network-nodes") as GeoJSONSource | undefined)?.setData({
      type: "FeatureCollection",
      features: nodeFeatures,
    });

    (map.getSource("user-location") as GeoJSONSource | undefined)?.setData({
      type: "FeatureCollection",
      features: gpsFeatures,
    });
  };

  useEffect(() => {
    if (!containerRef.current || mapRef.current) return;

    setWorkerUrl("/maplibre-gl-worker.mjs");

    const map = new MapLibreMap({
      container: containerRef.current,
      style: OPENFREEMAP_DARK_STYLE,
      center: [center.lon, center.lat],
      zoom,
      attributionControl: {},
    });

    map.addControl(new NavigationControl(), "top-left");

    map.on("load", () => {
      loadedRef.current = true;

      map.addSource("network-arcs", {
        type: "geojson",
        data: { type: "FeatureCollection", features: [] },
      });
      map.addLayer({
        id: "network-arcs-layer",
        type: "line",
        source: "network-arcs",
        paint: {
          "line-color": "#64748b",
          "line-width": 2.5,
          "line-opacity": 0.55,
        },
      });

      map.addSource("active-path", {
        type: "geojson",
        data: { type: "FeatureCollection", features: [] },
      });
      map.addLayer({
        id: "active-path-layer",
        type: "line",
        source: "active-path",
        layout: { "line-cap": "round", "line-join": "round" },
        paint: {
          "line-color": "#38bdf8",
          "line-width": 5,
          "line-opacity": 0.95,
        },
      });

      map.addSource("network-nodes", {
        type: "geojson",
        data: { type: "FeatureCollection", features: [] },
      });
      map.addLayer({
        id: "network-nodes-layer",
        type: "circle",
        source: "network-nodes",
        paint: {
          "circle-radius": [
            "match",
            ["get", "role"],
            "source",
            8,
            "target",
            8,
            5,
          ],
          "circle-color": [
            "match",
            ["get", "role"],
            "source",
            "#10b981",
            "target",
            "#f43f5e",
            "#94a3b8",
          ],
          "circle-stroke-width": 2,
          "circle-stroke-color": "#ffffff",
        },
      });

      map.addSource("user-location", {
        type: "geojson",
        data: { type: "FeatureCollection", features: [] },
      });
      map.addLayer({
        id: "user-location-layer",
        type: "circle",
        source: "user-location",
        paint: {
          "circle-radius": 8,
          "circle-color": "#3b82f6",
          "circle-stroke-width": 2.5,
          "circle-stroke-color": "#ffffff",
        },
      });

      map.on("click", "network-nodes-layer", (e) => {
        const feature = e.features?.[0];
        const id = feature?.properties?.id;
        if (typeof id === "number" && onSelectNodeRef.current) {
          onSelectNodeRef.current(id);
        }
      });

      map.on("mouseenter", "network-nodes-layer", () => {
        map.getCanvas().style.cursor = "pointer";
      });
      map.on("mouseleave", "network-nodes-layer", () => {
        map.getCanvas().style.cursor = "";
      });

      syncLayers();
    });

    mapRef.current = map;

    return () => {
      loadedRef.current = false;
      map.remove();
      mapRef.current = null;
    };
  }, [center.lat, center.lon, zoom]);

  useEffect(() => {
    syncLayers();
  }, [nodes, arcs, sourceNode, targetNode, activePath, userLocation]);

  return (
    <div className="relative w-full h-full min-h-[500px] rounded-xl overflow-hidden border border-slate-800 bg-slate-950">
      <div ref={containerRef} className="w-full h-full" />
      <MapLegend />
    </div>
  );
}
