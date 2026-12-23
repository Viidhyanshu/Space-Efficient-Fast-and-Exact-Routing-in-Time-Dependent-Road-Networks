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
  updateTraffic,
  type EngineStats,
  type IntervalResponse,
  type ProfileResponse,
  type RouteResponse,
} from "@/lib/catchupApi";
import type { LatLon, RoadArc, RoadNode } from "@/types/routing";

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
  const [trafficSeq, setTrafficSeq] = useState(0);
  const [graphReadySeq, setGraphReadySeq] = useState(0);
  const [coverageError, setCoverageError] = useState<string | null>(null);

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

  // Validate origin/destination against the loaded city map bounds (no OSRM calls)
  const outOfBounds = (() => {
    if (!origin || !destination || !engineStats?.bounds) return false;
    const { min_lat, max_lat, min_lon, max_lon } = engineStats.bounds;
    const pad = 0.02;
    return (
      origin.lat < min_lat - pad ||
      origin.lat > max_lat + pad ||
      origin.lon < min_lon - pad ||
      origin.lon > max_lon + pad ||
      destination.lat < min_lat - pad ||
      destination.lat > max_lat + pad ||
      destination.lon < min_lon - pad ||
      destination.lon > max_lon + pad
    );
  })();

  // Query the fixed backend graph directly for 24h Profile & Interval
  useEffect(() => {
    if (!origin || !destination || !backendConnected) {
      setCoverageError(null);
      return;
    }
    if (outOfBounds) {
      setCoverageError(
        "Selected locations are outside the loaded city map coverage. Pick points inside the active city."
      );
      setRouteResult(null);
      setProfileResult(null);
      setIntervalResult(null);
      setRoutingLoading(false);
      return;
    }
    setCoverageError(null);
    let cancelled = false;
    Promise.resolve().then(() => {
      if (!cancelled) setRoutingLoading(true);
    });
    setGraphReadySeq((seq) => seq + 1);

    Promise.all([
      fetchProfile(origin.lat, origin.lon, destination.lat, destination.lon),
      fetchInterval(origin.lat, origin.lon, destination.lat, destination.lon, 0, 86400),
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

    if (graphNodes.length === 0) {
      fetchGraph()
        .then((g) => {
          if (cancelled) return;
          setGraphNodes(g.nodes);
          setGraphArcs(g.arcs);
        })
        .catch(() => {});
    }

    return () => {
      cancelled = true;
    };
  }, [origin, destination, backendConnected, graphNodes.length, outOfBounds]);

  // Query CCH-EA route whenever graph is ready, departureSec changes, or traffic updates
  useEffect(() => {
    if (!origin || !destination || !backendConnected || graphReadySeq === 0 || outOfBounds) return;
    let cancelled = false;
    Promise.resolve().then(() => {
      if (!cancelled) setRoutingLoading(true);
    });
    fetchRoute(origin.lat, origin.lon, destination.lat, destination.lon, departureSec)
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
  }, [origin, destination, departureSec, trafficSeq, graphReadySeq, backendConnected, outOfBounds]);

  // Refresh profile/interval after live traffic re-customization
  useEffect(() => {
    if (!origin || !destination || !backendConnected || trafficSeq === 0) return;
    let cancelled = false;
    Promise.all([
      fetchProfile(origin.lat, origin.lon, destination.lat, destination.lon),
      fetchInterval(origin.lat, origin.lon, destination.lat, destination.lon, 0, 86400),
    ])
      .then(([prof, iv]) => {
        if (cancelled) return;
        setProfileResult(prof);
        setIntervalResult(iv);
      })
      .catch(() => {});
    return () => {
      cancelled = true;
    };
  }, [origin, destination, trafficSeq, backendConnected]);

  const handleSimulateTraffic = useCallback(() => {
    if (!routeResult || routeResult.nodes.length < 2) return;
    const u = routeResult.nodes[0];
    const v = routeResult.nodes[1];
    const arc = graphArcs.find((a) => a.from === u && a.to === v);
    if (!arc) return;
    updateTraffic(arc.id, 3.0)
      .then((newStats) => {
        setEngineStats(newStats);
        setTrafficSeq((s) => s + 1);
      })
      .catch(() => {});
  }, [routeResult, graphArcs]);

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
          alternatives={[]}
          selectedAltIndex={0}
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

      {/* Bottom-right control stack: Theme -> GPS -> Zoom (above ScaleControl) */}
      <div className="fixed bottom-20 sm:bottom-16 right-3 z-20 flex flex-col items-center gap-2">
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
        onSimulateTraffic={handleSimulateTraffic}
        backendConnected={backendConnected}
        loading={routingLoading}
        directionsOpen={directionsOpen}
      />

      {/* Out-of-coverage warning banner */}
      {coverageError && (
        <div
          className={`fixed top-4 left-1/2 -translate-x-1/2 z-30 max-w-md px-4 py-2.5 rounded-xl shadow-lg text-sm font-medium border ${
            theme === "dark"
              ? "bg-amber-950/90 text-amber-200 border-amber-700"
              : "bg-amber-50 text-amber-900 border-amber-300"
          }`}
        >
          {coverageError}
        </div>
      )}

      <RoutingMap
        theme={theme}
        nodes={graphNodes}
        arcs={[]}
        activePath={routeResult?.nodes ?? []}
        activeCoordinates={routeResult?.found ? routeResult.coordinates : undefined}
        alternativePaths={[]}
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
