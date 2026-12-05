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
import { getCurrentLocation } from "@/lib/geolocation";
import type { LatLon } from "@/types/routing";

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

  const handleMapClick = useCallback(
    (coords: LatLon) => {
      if (!directionsOpen) return;
      if (activeField === "origin") {
        setOrigin(coords);
        setActiveField("destination");
      } else {
        setDestination(coords);
      }
    },
    [directionsOpen, activeField]
  );

  return (
    <main className="relative w-screen h-screen overflow-hidden">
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
      <div className="fixed bottom-16 right-3 z-20 flex flex-col items-center gap-2">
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

      <RoutingMap
        theme={theme}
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
