"use client";

import { useCallback, useEffect, useRef } from "react";
import {
  Map as MapLibreMap,
  ScaleControl,
  setWorkerCount,
  setWorkerUrl,
  type GeoJSONSource,
} from "maplibre-gl";
import "maplibre-gl/dist/maplibre-gl.css";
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
  activeCoordinates?: [number, number][];
  alternativePaths?: [number, number][][];
  userLocation?: LatLon | null;
  userLocationZoom?: number;
  userLocationSeq?: number;
  searchedLocation?: (LatLon & { label?: string }) | null;
  originLocation?: (LatLon & { label?: string }) | null;
  destinationLocation?: (LatLon & { label?: string }) | null;
  onSelectNode?: (nodeId: number) => void;
  onMapClick?: (coords: LatLon) => void;
  onMapReady?: (map: MapLibreMap) => void;
  onBearingChange?: (bearing: number) => void;
}

const DEFAULT_CENTER: LatLon = { lat: 49.0069, lon: 8.4037 };
const LIBERTY_STYLE_URL = "https://tiles.openfreemap.org/styles/liberty";
const FIORD_STYLE_URL = "https://tiles.openfreemap.org/styles/fiord";

function ensureFiordPoiLayers(map: MapLibreMap) {
  if (!map.getSource("openmaptiles")) return;

  const textField = [
    "case",
    ["has", "name:nonlatin"],
    ["concat", ["get", "name:latin"], "\n", ["get", "name:nonlatin"]],
    ["coalesce", ["get", "name_en"], ["get", "name"]],
  ];

  const poiIcon = [
    "match",
    ["get", "subclass"],
    ["florist", "furniture"],
    ["get", "subclass"],
    ["get", "class"],
  ];

  const poiTiers: Array<{ id: string; minzoom: number; filter: unknown[] }> = [
    {
      id: "poi_r20",
      minzoom: 17,
      filter: ["all", ["match", ["geometry-type"], ["MultiPoint", "Point"], true, false], [">=", ["get", "rank"], 20]],
    },
    {
      id: "poi_r7",
      minzoom: 16,
      filter: ["all", ["match", ["geometry-type"], ["MultiPoint", "Point"], true, false], [">=", ["get", "rank"], 7], ["<", ["get", "rank"], 20]],
    },
    {
      id: "poi_r1",
      minzoom: 15,
      filter: ["all", ["match", ["geometry-type"], ["MultiPoint", "Point"], true, false], [">=", ["get", "rank"], 1], ["<", ["get", "rank"], 7]],
    },
  ];

  for (const tier of poiTiers) {
    if (!map.getLayer(tier.id)) {
      map.addLayer({
        id: tier.id,
        type: "symbol",
        source: "openmaptiles",
        "source-layer": "poi",
        minzoom: tier.minzoom,
        // eslint-disable-next-line @typescript-eslint/no-explicit-any
        filter: tier.filter as any,
        layout: {
          // eslint-disable-next-line @typescript-eslint/no-explicit-any
          "icon-image": poiIcon as any,
          "icon-optional": true,
          "text-anchor": "top",
          // eslint-disable-next-line @typescript-eslint/no-explicit-any
          "text-field": textField as any,
          "text-font": ["Noto Sans Italic"],
          "text-max-width": 9,
          "text-offset": [0, 0.6],
          "text-size": 12,
        },
        paint: {
          "text-color": "#cbd5e1",
          "text-halo-blur": 0.5,
          "text-halo-color": "#1e293b",
          "text-halo-width": 1.2,
        },
      });
    }
  }

  if (!map.getLayer("poi_transit")) {
    map.addLayer({
      id: "poi_transit",
      type: "symbol",
      source: "openmaptiles",
      "source-layer": "poi",
      filter: ["match", ["get", "class"], ["airport", "bus", "rail"], true, false],
      layout: {
        "icon-image": ["to-string", ["get", "class"]],
        "icon-size": 0.7,
        "icon-optional": true,
        "text-anchor": "left",
        // eslint-disable-next-line @typescript-eslint/no-explicit-any
        "text-field": textField as any,
        "text-font": ["Noto Sans Italic"],
        "text-max-width": 9,
        "text-offset": [0.9, 0],
        "text-size": 12,
      },
      paint: {
        "text-color": "#7dd3fc",
        "text-halo-blur": 0.5,
        "text-halo-color": "#1e293b",
        "text-halo-width": 1.2,
      },
    });
  }
}

function installMissingImageResolver(map: MapLibreMap) {
  // Supply a 1x1 transparent fallback for POI icons absent from the style sprite
  // (e.g. swimming_pool, gate, office, bollard, atm, lift_gate, etc.).
  map.setMissingStyleImageResolver((id) => {
    if (!id || map.hasImage(id)) return;
    map.addImage(id, { width: 1, height: 1, data: new Uint8Array(4) });
  });
}

function applyLabelZoomRanges(map: MapLibreMap) {
  ensureFiordPoiLayers(map);
  for (const poiLayer of ["poi_r1", "poi_r7", "poi_r20"]) {
    if (map.getLayer(poiLayer)) {
      map.setLayerZoomRange(poiLayer, 11, 24);
      map.setLayoutProperty(poiLayer, "icon-optional", true);
    }
  }
  if (map.getLayer("highway-name-major")) map.setLayerZoomRange("highway-name-major", 10, 24);
  if (map.getLayer("highway-name-minor")) map.setLayerZoomRange("highway-name-minor", 12, 24);
  if (map.getLayer("highway-name-path")) map.setLayerZoomRange("highway-name-path", 13, 24);
}

export default function RoutingMap({
  center = DEFAULT_CENTER,
  zoom = 13,
  theme = "light",
  nodes = [],
  arcs = [],
  sourceNode = null,
  targetNode = null,
  activePath = [],
  activeCoordinates,
  alternativePaths = [],
  userLocation = null,
  userLocationZoom = 14,
  userLocationSeq = 0,
  searchedLocation = null,
  originLocation = null,
  destinationLocation = null,
  onSelectNode,
  onMapClick,
  onMapReady,
  onBearingChange,
}: RoutingMapProps) {
  const containerRef = useRef<HTMLDivElement | null>(null);
  const mapRef = useRef<MapLibreMap | null>(null);
  const loadedRef = useRef<boolean>(false);
  const styleThemeRef = useRef<"dark" | "light">(theme);
  const onSelectNodeRef = useRef(onSelectNode);
  onSelectNodeRef.current = onSelectNode;
  const onMapClickRef = useRef(onMapClick);
  onMapClickRef.current = onMapClick;
  const onMapReadyRef = useRef(onMapReady);
  onMapReadyRef.current = onMapReady;
  const onBearingChangeRef = useRef(onBearingChange);
  onBearingChangeRef.current = onBearingChange;

  const dataRef = useRef({
    nodes,
    arcs,
    sourceNode,
    targetNode,
    activePath,
    activeCoordinates,
    alternativePaths,
    userLocation,
    searchedLocation,
    originLocation,
    destinationLocation,
  });
  dataRef.current = {
    nodes,
    arcs,
    sourceNode,
    targetNode,
    activePath,
    activeCoordinates,
    alternativePaths,
    userLocation,
    searchedLocation,
    originLocation,
    destinationLocation,
  };

  const syncLayers = useCallback(() => {
    const map = mapRef.current;
    if (!map || !loadedRef.current) return;

    const {
      nodes: curNodes,
      arcs: curArcs,
      sourceNode: s,
      targetNode: t,
      activePath: path,
      activeCoordinates: explicitCoords,
      alternativePaths: altPaths,
      userLocation: gps,
      searchedLocation: searched,
      originLocation: orig,
      destinationLocation: dest,
    } = dataRef.current;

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

    const pathCoords: [number, number][] =
      explicitCoords && explicitCoords.length >= 2 ? explicitCoords : [];
    if (pathCoords.length === 0) {
      for (const id of path) {
        const n = nodeById.get(id);
        if (n) pathCoords.push([n.lon, n.lat]);
      }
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

    (map.getSource("alt-paths") as GeoJSONSource | undefined)?.setData({
      type: "FeatureCollection",
      features: altPaths
        .filter((coords) => coords.length >= 2)
        .map((coords, idx) => ({
          type: "Feature",
          properties: { idx },
          geometry: { type: "LineString", coordinates: coords },
        })),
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

    const effectivePin = dest ?? searched;
    const searchedFeatures: GeoJSON.Feature<GeoJSON.Point>[] = effectivePin
      ? [
          {
            type: "Feature",
            properties: { label: effectivePin.label ?? "" },
            geometry: { type: "Point", coordinates: [effectivePin.lon, effectivePin.lat] },
          },
        ]
      : [];

    (map.getSource("searched-location") as GeoJSONSource | undefined)?.setData({
      type: "FeatureCollection",
      features: searchedFeatures,
    });

    const originFeatures: GeoJSON.Feature<GeoJSON.Point>[] = orig
      ? [
          {
            type: "Feature",
            properties: { label: orig.label ?? "" },
            geometry: { type: "Point", coordinates: [orig.lon, orig.lat] },
          },
        ]
      : [];

    (map.getSource("origin-location") as GeoJSONSource | undefined)?.setData({
      type: "FeatureCollection",
      features: originFeatures,
    });
  }, []);

  const ensureSourcesAndLayers = useCallback(
    (map: MapLibreMap) => {
      if (!map.getSource("network-arcs")) {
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
      }

      if (!map.getSource("alt-paths")) {
        map.addSource("alt-paths", {
          type: "geojson",
          data: { type: "FeatureCollection", features: [] },
        });
        map.addLayer({
          id: "alt-paths-layer",
          type: "line",
          source: "alt-paths",
          layout: { "line-cap": "round", "line-join": "round" },
          paint: {
            "line-color": "#94a3b8",
            "line-width": 4,
            "line-opacity": 0.65,
          },
        });
      }

      if (!map.getSource("active-path")) {
        map.addSource("active-path", {
          type: "geojson",
          data: { type: "FeatureCollection", features: [] },
        });
        map.addLayer({
          id: "active-path-casing",
          type: "line",
          source: "active-path",
          layout: { "line-cap": "round", "line-join": "round" },
          paint: {
            "line-color": "#174ea6",
            "line-width": 5,
            "line-opacity": 0.9,
          },
        });
        map.addLayer({
          id: "active-path-layer",
          type: "line",
          source: "active-path",
          layout: { "line-cap": "round", "line-join": "round" },
          paint: {
            "line-color": "#1a73e8",
            "line-width": 4,
            "line-opacity": 1,
          },
        });
      }

      if (!map.getSource("network-nodes")) {
        map.addSource("network-nodes", {
          type: "geojson",
          data: { type: "FeatureCollection", features: [] },
        });
        map.addLayer({
          id: "network-nodes-layer",
          type: "circle",
          source: "network-nodes",
          paint: {
            "circle-radius": ["match", ["get", "role"], "source", 8, "target", 8, 0],
            "circle-color": [
              "match",
              ["get", "role"],
              "source",
              "#10b981",
              "target",
              "#f43f5e",
              "#94a3b8",
            ],
            "circle-stroke-width": ["match", ["get", "role"], "source", 2, "target", 2, 0],
            "circle-stroke-color": "#ffffff",
          },
        });
      }

      if (!map.getSource("user-location")) {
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
      }

      if (!map.getSource("searched-location")) {
        map.addSource("searched-location", {
          type: "geojson",
          data: { type: "FeatureCollection", features: [] },
        });
        map.addLayer({
          id: "searched-location-layer",
          type: "circle",
          source: "searched-location",
          paint: {
            "circle-radius": 9,
            "circle-color": "#f43f5e",
            "circle-stroke-width": 2.5,
            "circle-stroke-color": "#ffffff",
          },
        });
      }

      if (!map.getSource("origin-location")) {
        map.addSource("origin-location", {
          type: "geojson",
          data: { type: "FeatureCollection", features: [] },
        });
        map.addLayer({
          id: "origin-location-layer",
          type: "circle",
          source: "origin-location",
          paint: {
            "circle-radius": 8,
            "circle-color": "#10b981",
            "circle-stroke-width": 2.5,
            "circle-stroke-color": "#ffffff",
          },
        });
      }

      syncLayers();
    },
    [syncLayers]
  );

  useEffect(() => {
    if (!containerRef.current || mapRef.current) return;

    setWorkerUrl("/maplibre-gl-worker.mjs");
    setWorkerCount(1);

    const initialCenter = userLocation ?? center;
    const initialZoom = userLocation ? 14 : zoom;

    const map = new MapLibreMap({
      container: containerRef.current,
      style: theme === "dark" ? FIORD_STYLE_URL : LIBERTY_STYLE_URL,
      center: [initialCenter.lon, initialCenter.lat],
      zoom: initialZoom,
      fadeDuration: 0,
      refreshExpiredTiles: false,
      attributionControl: {},
    });
    styleThemeRef.current = theme;

    installMissingImageResolver(map);

    map.addControl(new ScaleControl({ maxWidth: 120, unit: "metric" }), "bottom-right");
    map.on("rotate", () => {
      onBearingChangeRef.current?.(map.getBearing());
    });
    onMapReadyRef.current?.(map);

    map.on("load", () => {
      loadedRef.current = true;
      applyLabelZoomRanges(map);
      ensureSourcesAndLayers(map);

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

      map.on("click", (e) => {
        onMapClickRef.current?.({ lat: e.lngLat.lat, lon: e.lngLat.lng });
      });
    });

    mapRef.current = map;

    return () => {
      loadedRef.current = false;
      map.remove();
      mapRef.current = null;
    };
    // Initialize MapLibre once on mount
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, []);

  useEffect(() => {
    if (mapRef.current) {
      installMissingImageResolver(mapRef.current);
    }
  });

  useEffect(() => {
    const map = mapRef.current;
    if (!map || styleThemeRef.current === theme) return;
    styleThemeRef.current = theme;
    loadedRef.current = false;

    const handleStyleLoad = () => {
      loadedRef.current = true;
      applyLabelZoomRanges(map);
      ensureSourcesAndLayers(map);
    };
    map.once("style.load", handleStyleLoad);
    map.setStyle(theme === "dark" ? FIORD_STYLE_URL : LIBERTY_STYLE_URL);

    return () => {
      map.off("style.load", handleStyleLoad);
    };
  }, [theme, ensureSourcesAndLayers]);

  useEffect(() => {
    syncLayers();
  }, [
    nodes,
    arcs,
    sourceNode,
    targetNode,
    activePath,
    activeCoordinates,
    alternativePaths,
    userLocation,
    searchedLocation,
    originLocation,
    destinationLocation,
    syncLayers,
  ]);

  useEffect(() => {
    const map = mapRef.current;
    if (!map || !userLocation) return;
    map.flyTo({
      center: [userLocation.lon, userLocation.lat],
      zoom: userLocationZoom,
      duration: 800,
    });
  }, [userLocation, userLocationZoom, userLocationSeq]);

  useEffect(() => {
    const map = mapRef.current;
    if (!map || !searchedLocation) return;
    map.flyTo({
      center: [searchedLocation.lon, searchedLocation.lat],
      zoom: 15,
      duration: 800,
    });
  }, [searchedLocation]);

  return (
    <div className="relative w-full h-full">
      <div ref={containerRef} className="w-full h-full" />
    </div>
  );
}
