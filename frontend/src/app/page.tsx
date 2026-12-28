"use client";

import { useCallback, useEffect, useState } from "react";
import type { Map as MapLibreMap } from "maplibre-gl";
import { RoutingMap } from "@/components/RoutingMap";
import { ThemeToggle, type MapTheme } from "@/components/ThemeToggle";
import { GpsButton } from "@/components/GpsButton";
import { ZoomControls } from "@/components/ZoomControls";
import { CompassButton } from "@/components/CompassButton";
import { SearchBar } from "@/components/SearchBar";
import { DirectionsPanel, type LocationPoint } from "@/components/DirectionsPanel";
import { CatchupPanel } from "@/components/CatchupPanel";
import { getCurrentLocation } from "@/lib/geolocation";
import {
  fetchGraph,
  fetchInterval,
  fetchProfile,
  fetchRoute,
  fetchStats,
  loadOsmGraph,
  type EngineStats,
  type IntervalResponse,
  type ProfileResponse,
  type RouteResponse,
} from "@/lib/catchupApi";
import type { AlternativeRoute, LatLon, RoadArc, RoadNode } from "@/types/routing";

const LAST_LOC_KEY = "routewise_last_location";

export default function Home() {
  const [theme, setTheme] = useState<MapTheme>("light");
  const [userLocation, setUserLocation] = useState<LatLon | null>(() => {
    if (typeof window === "undefined") return null;
    try {
      const saved = localStorage.getItem(LAST_LOC_KEY);
      if (saved) {
        const parsed = JSON.parse(saved) as LatLon;
        if (typeof parsed.lat === "number" && typeof parsed.lon === "number") {
          return parsed;
        }
      }
    } catch {
      // Ignore storage errors
    }
    return null;
  });
  const [searchedLocation, setSearchedLocation] = useState<LocationPoint | null>(null);

  const [directionsOpen, setDirectionsOpen] = useState(false);
  const [origin, setOrigin] = useState<LocationPoint | null>(null);
  const [destination, setDestination] = useState<LocationPoint | null>(null);
  const [activeField, setActiveField] = useState<"origin" | "destination">("origin");

  const [mapInstance, setMapInstance] = useState<MapLibreMap | null>(null);
  const [bearing, setBearing] = useState<number>(0);
  const [userLocationZoom, setUserLocationZoom] = useState<number>(14);
  const [userLocationSeq, setUserLocationSeq] = useState<number>(0);

  const [graphNodes, setGraphNodes] = useState<RoadNode[]>([]);
  const [graphArcs, setGraphArcs] = useState<RoadArc[]>([]);
  const [engineStats, setEngineStats] = useState<EngineStats | null>(null);
  const [backendConnected, setBackendConnected] = useState(false);
  const [departureSec, setDepartureSec] = useState<number>(28800);
  const [routeResult, setRouteResult] = useState<RouteResponse | null>(null);
  const [profileResult, setProfileResult] = useState<ProfileResponse | null>(null);
  const [intervalResult, setIntervalResult] = useState<IntervalResponse | null>(null);
  const [routingLoading, setRoutingLoading] = useState(false);
  const [graphReadySeq, setGraphReadySeq] = useState(0);
  const [activeGraphId, setActiveGraphId] = useState<string | null>(null);
  const [alternatives, setAlternatives] = useState<AlternativeRoute[]>([]);
  const [selectedAltIndex, setSelectedAltIndex] = useState(0);
  const [plannerCollapsed, setPlannerCollapsed] = useState(false);

  useEffect(() => {
    if (typeof window !== "undefined" && window.innerWidth < 640) {
      setPlannerCollapsed(true);
    }
  }, []);

  const handleLocationFound = useCallback((coords: LatLon, targetZoom = 14) => {
    setUserLocation(coords);
    setUserLocationZoom(targetZoom);
    setUserLocationSeq((s) => s + 1);
    try {
      localStorage.setItem(LAST_LOC_KEY, JSON.stringify(coords));
    } catch {
      // Ignore storage errors
    }
  }, []);

  // Always center on user's current location on initial load
  useEffect(() => {
    let cancelled = false;
    getCurrentLocation().then((res) => {
      if (!cancelled && res) {
        handleLocationFound(res.coords);
      }
    });
    return () => {
      cancelled = true;
    };
  }, [handleLocationFound]);

  const handleZoomIn = useCallback(() => {
    mapInstance?.zoomIn({ duration: 250 });
  }, [mapInstance]);

  const handleZoomOut = useCallback(() => {
    mapInstance?.zoomOut({ duration: 250 });
  }, [mapInstance]);

  const handleResetNorth = useCallback(() => {
    mapInstance?.easeTo({ bearing: 0, pitch: 0, duration: 400 });
  }, [mapInstance]);

  const handleRotate = useCallback(
    (nextBearing: number) => {
      mapInstance?.setBearing(nextBearing);
    },
    [mapInstance]
  );

  const handleOpenDirections = useCallback(() => {
    if (searchedLocation && !destination) {
      setDestination(searchedLocation);
    }
    setDirectionsOpen(true);
  }, [searchedLocation, destination]);

  const handleSwap = useCallback(() => {
    setOrigin(destination);
    setDestination(origin);
  }, [origin, destination]);

  // Load road network and engine stats from C++20 CATCHUp backend
  useEffect(() => {
    let cancelled = false;
    Promise.all([fetchStats(), fetchGraph()])
      .then(([s, g]) => {
        if (cancelled) return;
        setEngineStats(s);
        setGraphNodes(g.nodes);
        setGraphArcs(g.arcs);
        setBackendConnected(true);
      })
      .catch(() => {
        if (!cancelled) setBackendConnected(false);
      });
    return () => {
      cancelled = true;
    };
  }, []);

  // Hybrid routing:
  // - Inside the startup city map bounds -> Option A (direct query, zero OSRM, no graph_id)
  // - Anywhere outside -> Option B (load isolated graph with its own graph_id)
  const insideDefaultBounds = (() => {
    if (!origin || !destination || !engineStats?.bounds) return false;
    const { min_lat, max_lat, min_lon, max_lon } = engineStats.bounds;
    const pad = 0.002;
    return (
      origin.lat >= min_lat - pad &&
      origin.lat <= max_lat + pad &&
      origin.lon >= min_lon - pad &&
      origin.lon <= max_lon + pad &&
      destination.lat >= min_lat - pad &&
      destination.lat <= max_lat + pad &&
      destination.lon >= min_lon - pad &&
      destination.lon <= max_lon + pad
    );
  })();

  // Load graph (Option B if outside startup city) then compute 24h Profile & Interval
  useEffect(() => {
    if (!origin || !destination || !backendConnected) return;
    let cancelled = false;
    Promise.resolve().then(() => {
      if (!cancelled) setRoutingLoading(true);
    });

    const loadProfileAndGraph = (gid: string | null) => {
      setActiveGraphId(gid);
      setGraphReadySeq((seq) => seq + 1);
      Promise.all([
        fetchProfile(origin.lat, origin.lon, destination.lat, destination.lon, gid),
        fetchInterval(origin.lat, origin.lon, destination.lat, destination.lon, 0, 86400, gid),
      ])
        .then(([prof, iv]) => {
          if (cancelled) return;
          setProfileResult(prof);
          setIntervalResult(iv);
        })
        .catch(() => {
          if (!cancelled) {
            setProfileResult(null);
            setIntervalResult(null);
          }
        });

      fetchGraph(gid)
        .then((g) => {
          if (cancelled) return;
          setGraphNodes(g.nodes);
          setGraphArcs(g.arcs);
        })
        .catch(() => {});
    };

    if (insideDefaultBounds) {
      // Option A: route directly on startup fixed city graph (zero OSRM)
      setAlternatives([]);
      setSelectedAltIndex(0);
      loadProfileAndGraph(null);
    } else {
      // Option B: dynamically load isolated graph under its own graph_id
      loadOsmGraph(origin.lat, origin.lon, destination.lat, destination.lon)
        .then((osmRes) => {
          if (cancelled) return;
          setAlternatives(osmRes.alternatives);
          setSelectedAltIndex(0);
          if (osmRes.stats) setEngineStats((prev) => prev ?? osmRes.stats);
          loadProfileAndGraph(osmRes.graphId);
        })
        .catch(() => {
          if (!cancelled) {
            setProfileResult(null);
            setIntervalResult(null);
            setRoutingLoading(false);
          }
        });
    }

    return () => {
      cancelled = true;
    };
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [origin, destination, backendConnected]);

  // Query CCH-EA route whenever graph is ready, departureSec changes, or traffic updates
  useEffect(() => {
    if (!origin || !destination || !backendConnected || graphReadySeq === 0) return;
    let cancelled = false;
    Promise.resolve().then(() => {
      if (!cancelled) setRoutingLoading(true);
    });
    fetchRoute(
      origin.lat,
      origin.lon,
      destination.lat,
      destination.lon,
      departureSec,
      activeGraphId
    )
      .then((res) => {
        if (!cancelled) setRouteResult(res);
      })
      .catch(() => {
        if (!cancelled) setRouteResult(null);
      })
      .finally(() => {
        if (!cancelled) setRoutingLoading(false);
      });
    return () => {
      cancelled = true;
    };
  }, [origin, destination, departureSec, graphReadySeq, backendConnected, activeGraphId]);

  const handleMapClick = useCallback(
    (coords: LatLon) => {
      if (!directionsOpen || activeField !== "origin") return;
      setOrigin(coords);
      setActiveField("destination");
    },
    [directionsOpen, activeField]
  );

  return (
    <main className="relative w-screen h-[100dvh] overflow-hidden">
      {/* Top-left Search Bar or Directions Panel */}
      {directionsOpen ? (
        <DirectionsPanel
          theme={theme}
          origin={origin}
          destination={destination}
          activeField={activeField}
          onChangeActiveField={setActiveField}
          onChangeOrigin={setOrigin}
          onChangeDestination={setDestination}
          onLocationFound={handleLocationFound}
          onSwap={handleSwap}
          onClose={() => setDirectionsOpen(false)}
          alternatives={alternatives}
          selectedAltIndex={selectedAltIndex}
          onSelectAlternative={setSelectedAltIndex}
          cchTravelTimeSec={routeResult?.found ? routeResult.travel_time : null}
          departureSec={departureSec}
        />
      ) : (
        <SearchBar
          theme={theme}
          onSelectLocation={setSearchedLocation}
          onDirectionsClick={handleOpenDirections}
        />
      )}

      {/* Top-right Compass button */}
      <CompassButton
        theme={theme}
        bearing={bearing}
        onRotate={handleRotate}
        onResetNorth={handleResetNorth}
      />

      {/* Bottom-right control stack: Planner (when collapsed) -> Theme -> GPS -> Zoom (above ScaleControl) */}
      <div className="fixed bottom-20 sm:bottom-16 right-3 z-20 flex flex-col items-center">
        <div
          className={`transition-all duration-200 ease-out origin-bottom ${
            plannerCollapsed
              ? "h-9 mb-2 opacity-100 scale-100 pointer-events-auto"
              : "h-0 mb-0 opacity-0 scale-75 pointer-events-none"
          }`}
        >
          <button
            type="button"
            onClick={() => setPlannerCollapsed(false)}
            aria-label="Open Trip Time Planner"
            aria-hidden={!plannerCollapsed}
            tabIndex={plannerCollapsed ? 0 : -1}
            title="Trip Time Planner"
            className={`relative w-9 h-9 flex items-center justify-center rounded-xl shadow-md border backdrop-blur-md transition cursor-pointer ${
              theme === "dark"
                ? "bg-slate-900/90 border-slate-700 text-emerald-400 hover:bg-slate-800"
                : "bg-white/95 border-slate-200 text-emerald-700 hover:bg-slate-100"
            }`}
          >
            <svg
              className="w-4 h-4"
              viewBox="0 0 24 24"
              fill="none"
              stroke="currentColor"
              strokeWidth="2.2"
              strokeLinecap="round"
              strokeLinejoin="round"
            >
              <circle cx="12" cy="12" r="9" />
              <path d="M12 7v5l3 2" />
            </svg>
            <span
              className={`absolute -top-0.5 -right-0.5 h-2.5 w-2.5 rounded-full border-2 ${
                theme === "dark" ? "border-slate-900" : "border-white"
              } ${backendConnected ? "bg-emerald-500" : "bg-amber-500"}`}
            />
          </button>
        </div>
        <div className="flex flex-col items-center gap-2">
          <ThemeToggle
            theme={theme}
            onToggle={() => setTheme((prev) => (prev === "dark" ? "light" : "dark"))}
          />
          <GpsButton theme={theme} onLocationFound={handleLocationFound} />
          <ZoomControls
            theme={theme}
            onZoomIn={handleZoomIn}
            onZoomOut={handleZoomOut}
          />
        </div>
      </div>

      <CatchupPanel
        theme={theme}
        stats={engineStats}
        route={routeResult}
        profile={profileResult}
        interval={intervalResult}
        departureSec={departureSec}
        onChangeDepartureSec={setDepartureSec}
        backendConnected={backendConnected}
        loading={routingLoading}
        directionsOpen={directionsOpen}
        collapsed={plannerCollapsed}
        onToggleCollapse={() => setPlannerCollapsed((c) => !c)}
      />

      <RoutingMap
        theme={theme}
        nodes={graphNodes}
        arcs={[]}
        activePath={routeResult?.nodes ?? []}
        activeCoordinates={
          alternatives.length > 0
            ? alternatives[selectedAltIndex]?.coordinates
            : routeResult?.found
              ? routeResult.coordinates
              : undefined
        }
        alternativePaths={alternatives
          .filter((_, idx) => idx !== selectedAltIndex)
          .map((alt) => alt.coordinates)}
        userLocation={userLocation}
        userLocationZoom={userLocationZoom}
        userLocationSeq={userLocationSeq}
        searchedLocation={searchedLocation}
        originLocation={origin}
        destinationLocation={destination}
        onMapClick={handleMapClick}
        onMapReady={setMapInstance}
        onBearingChange={setBearing}
      />
    </main>
  );
}
