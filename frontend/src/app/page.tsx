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
  const [techOpen, setTechOpen] = useState(false);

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

      {/* Bottom-right control stack: Tech -> Planner -> Theme -> GPS -> Zoom (above ScaleControl) */}
      <div className="fixed bottom-20 sm:bottom-16 right-3 z-20 flex flex-col items-center gap-2">
        <button
          type="button"
          onClick={() => {
            setTechOpen((o) => {
              const next = !o;
              if (next) setPlannerCollapsed(true);
              return next;
            });
          }}
          aria-label="Toggle Technical details"
          aria-pressed={techOpen}
          title="Technical details"
          className={`w-9 h-9 flex items-center justify-center rounded-xl shadow-md border backdrop-blur-md transition cursor-pointer ${
            techOpen
              ? "bg-emerald-600 border-emerald-600 text-white"
              : theme === "dark"
                ? "bg-slate-900/90 border-slate-700 text-slate-300 hover:bg-slate-800"
                : "bg-white/95 border-slate-200 text-slate-700 hover:bg-slate-100"
          }`}
        >
          <svg
            className="w-4 h-4"
            viewBox="0 0 24 24"
            fill="none"
            stroke="currentColor"
            strokeWidth="2.1"
            strokeLinecap="round"
            strokeLinejoin="round"
          >
            <rect x="7" y="7" width="10" height="10" rx="2" />
            <path d="M9 1v3M15 1v3M9 20v3M15 20v3M20 9h3M20 14h3M1 9h3M1 14h3" />
          </svg>
        </button>
        <button
          type="button"
          onClick={() => {
            setPlannerCollapsed((c) => {
              const next = !c;
              if (!next) setTechOpen(false);
              return next;
            });
          }}
          aria-label="Toggle Trip Time Planner"
          aria-pressed={!plannerCollapsed}
          title="Trip Time Planner"
          className={`relative w-9 h-9 flex items-center justify-center rounded-xl shadow-md border backdrop-blur-md transition cursor-pointer ${
            !plannerCollapsed
              ? "bg-emerald-600 border-emerald-600 text-white"
              : theme === "dark"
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
        onToggleCollapse={() => {
          setPlannerCollapsed((c) => {
            const next = !c;
            if (!next) setTechOpen(false);
            return next;
          });
        }}
      />

      {/* Separate Technical Details Floating Card */}
      <div
        aria-hidden={!techOpen}
        className={`${
          directionsOpen ? "hidden sm:block " : ""
        }fixed bottom-4 left-3 right-[4.25rem] sm:left-auto sm:right-16 sm:bottom-4 sm:w-[340px] z-30 rounded-2xl border p-3.5 sm:p-4 shadow-xl backdrop-blur-md origin-bottom-right transition-all duration-300 ease-out ${
          techOpen
            ? "opacity-100 scale-100 translate-y-0 pointer-events-auto"
            : "opacity-0 scale-95 translate-y-3 pointer-events-none"
        } ${
          theme === "dark"
            ? "bg-slate-900/95 text-slate-100 border-slate-700/80"
            : "bg-white/96 text-slate-900 border-slate-200/90"
        }`}
      >
        <div className="flex items-center justify-between gap-2 mb-3">
          <div className="flex items-center gap-2 min-w-0">
            <span
              className={`flex h-6 w-6 shrink-0 items-center justify-center rounded-lg ${
                theme === "dark"
                  ? "bg-slate-800 text-emerald-400"
                  : "bg-emerald-50 text-emerald-700"
              }`}
            >
              <svg className="w-3.5 h-3.5" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2.1">
                <rect x="7" y="7" width="10" height="10" rx="2" />
                <path d="M9 1v3M15 1v3M9 20v3M15 20v3M20 9h3M20 14h3M1 9h3M1 14h3" strokeLinecap="round" />
              </svg>
            </span>
            <span className="text-sm font-bold tracking-tight truncate">Technical details</span>
          </div>
          <button
            type="button"
            onClick={() => setTechOpen(false)}
            aria-label="Close Technical details"
            className={`p-1 rounded-full transition cursor-pointer ${
              theme === "dark" ? "hover:bg-slate-800 text-slate-300" : "hover:bg-slate-100 text-slate-600"
            }`}
          >
            <svg className="w-4 h-4" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2.2" strokeLinecap="round" strokeLinejoin="round">
              <path d="m6 9 6 6 6-6" />
            </svg>
          </button>
        </div>

        {engineStats || (routeResult && routeResult.found) ? (
          <div className="grid grid-cols-2 gap-2.5 text-[11px] tabular-nums">
            {engineStats && (
              <>
                <div className="flex items-center gap-2">
                  <span className={`flex h-6 w-6 shrink-0 items-center justify-center rounded-full ${theme === "dark" ? "bg-slate-800 text-slate-300" : "bg-slate-100 text-slate-600"}`}>
                    <svg className="w-3.5 h-3.5" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
                      <path d="M9 3v6H3M15 3v6h6M9 21v-6H3M15 21v-6h6" strokeLinecap="round" strokeLinejoin="round" />
                    </svg>
                  </span>
                  <span className={theme === "dark" ? "text-slate-400" : "text-slate-500"}>
                    Intersections: <strong className={theme === "dark" ? "text-slate-200" : "text-slate-800"}>{engineStats.nodes}</strong>
                  </span>
                </div>
                <div className="flex items-center gap-2">
                  <span className={`flex h-6 w-6 shrink-0 items-center justify-center rounded-full ${theme === "dark" ? "bg-emerald-500/15 text-emerald-300" : "bg-emerald-50 text-emerald-700"}`}>
                    <svg className="w-3.5 h-3.5" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
                      <ellipse cx="12" cy="6" rx="7" ry="3" />
                      <path d="M5 6v6c0 1.66 3.13 3 7 3s7-1.34 7-3V6M5 12v6c0 1.66 3.13 3 7 3s7-1.34 7-3v-6" />
                    </svg>
                  </span>
                  <span className={theme === "dark" ? "text-slate-400" : "text-slate-500"}>
                    Index: <strong className={theme === "dark" ? "text-slate-200" : "text-slate-800"}>{(engineStats.expansion_memory_bytes / 1024).toFixed(1)} KB</strong>
                  </span>
                </div>
              </>
            )}
            {routeResult && routeResult.found && (
              <>
                <div className="flex items-center gap-2">
                  <span className={`flex h-6 w-6 shrink-0 items-center justify-center rounded-full ${theme === "dark" ? "bg-emerald-500/15 text-emerald-300" : "bg-emerald-50 text-emerald-700"}`}>
                    <svg className="w-3.5 h-3.5" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
                      <circle cx="12" cy="13" r="8" />
                      <path d="M12 9v4l2 2M9 2h6" strokeLinecap="round" />
                    </svg>
                  </span>
                  <span className={theme === "dark" ? "text-slate-400" : "text-slate-500"}>
                    Search time: <strong className={theme === "dark" ? "text-slate-200" : "text-slate-800"}>{routeResult.execution_time_ms.toFixed(2)} ms</strong>
                  </span>
                </div>
                <div className="flex items-center gap-2">
                  <span className={`flex h-6 w-6 shrink-0 items-center justify-center rounded-full ${theme === "dark" ? "bg-emerald-500/15 text-emerald-300" : "bg-emerald-50 text-emerald-700"}`}>
                    <svg className="w-3.5 h-3.5" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
                      <path d="M12 3l7 3v6c0 4.5-3 7.5-7 9-4-1.5-7-4.5-7-9V6l7-3z" strokeLinejoin="round" />
                      <path d="m9 12 2 2 4-4" strokeLinecap="round" strokeLinejoin="round" />
                    </svg>
                  </span>
                  <span className={theme === "dark" ? "text-slate-400" : "text-slate-500"}>
                    Steps checked: <strong className={theme === "dark" ? "text-slate-200" : "text-slate-800"}>{routeResult.queue_pops}</strong>
                  </span>
                </div>
              </>
            )}
          </div>
        ) : (
          <div className={`text-xs ${theme === "dark" ? "text-slate-400" : "text-slate-500"}`}>
            No routing data yet.
          </div>
        )}
      </div>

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
