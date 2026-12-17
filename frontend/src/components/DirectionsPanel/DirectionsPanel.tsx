"use client";

import { useCallback, useEffect, useRef, useState } from "react";
import type { AlternativeRoute, LatLon } from "@/types/routing";
import type { MapTheme } from "@/components/ThemeToggle";
import { getCurrentLocation } from "@/lib/geolocation";
import TravelModeBar, { type TravelMode } from "./TravelModeBar";

export type LocationPoint = LatLon & { label?: string };

export interface DirectionsPanelProps {
  theme: MapTheme;
  origin: LocationPoint | null;
  destination: LocationPoint | null;
  activeField: "origin" | "destination";
  onChangeActiveField: (field: "origin" | "destination") => void;
  onChangeOrigin: (point: LocationPoint | null) => void;
  onChangeDestination: (point: LocationPoint | null) => void;
  onLocationFound?: (coords: LatLon) => void;
  onSwap: () => void;
  onClose: () => void;
  alternatives?: AlternativeRoute[];
  selectedAltIndex?: number;
  onSelectAlternative?: (index: number) => void;
  cchTravelTimeSec?: number | null;
  departureSec?: number;
}

function timeDependentMultiplier(departureSec: number, routeIndex: number): number {
  const t = ((departureSec % 86400) + 86400) % 86400;
  const factor = routeIndex === 0 ? 1.15 : 0.75;
  const pts: [number, number][] = [
    [0, 1.0],
    [30600, 1.0 + 0.65 * factor],
    [43200, 1.1],
    [64800, 1.0 + 0.85 * factor],
    [79200, 1.0],
    [86400, 1.0],
  ];
  for (let i = 0; i + 1 < pts.length; i++) {
    const [t0, m0] = pts[i];
    const [t1, m1] = pts[i + 1];
    if (t >= t0 && t <= t1) {
      const ratio = t1 === t0 ? 0 : (t - t0) / (t1 - t0);
      return m0 + (m1 - m0) * ratio;
    }
  }
  return 1.0;
}

function formatDist(meters: number): string {
  if (meters >= 1000) return `${(meters / 1000).toFixed(1)} km`;
  return `${Math.round(meters)} m`;
}

function formatDur(sec: number): string {
  const mins = Math.round(sec / 60);
  if (mins < 60) return `${mins} min`;
  const h = Math.floor(mins / 60);
  const m = mins % 60;
  return `${h} hr ${m} min`;
}

interface Suggestion {
  id: string;
  name: string;
  subtitle: string;
  lat: number;
  lon: number;
}

const clientGeocodeCache = new Map<string, Suggestion[]>();

async function fetchPhotonSuggestions(
  query: string,
  bias: LatLon | null,
  signal?: AbortSignal
): Promise<Suggestion[]> {
  const biasKey = bias ? `${bias.lat.toFixed(1)},${bias.lon.toFixed(1)}` : "";
  const cacheKey = `${query.toLowerCase()}|${biasKey}`;
  const cached = clientGeocodeCache.get(cacheKey);
  if (cached) return cached;

  const params = new URLSearchParams({ q: query });
  if (bias) {
    params.set("lat", String(bias.lat));
    params.set("lon", String(bias.lon));
  }
  const res = await fetch(`/api/geocode?${params.toString()}`, { signal });
  if (!res.ok) {
    throw new Error(`Search request failed (${res.status})`);
  }
  const data = (await res.json()) as { results?: Suggestion[] };
  const results = data.results ?? [];
  if (results.length > 0) {
    clientGeocodeCache.set(cacheKey, results);
  }
  return results;
}

export default function DirectionsPanel({
  theme,
  origin,
  destination,
  activeField,
  onChangeActiveField,
  onChangeOrigin,
  onChangeDestination,
  onLocationFound,
  onSwap,
  onClose,
  alternatives = [],
  selectedAltIndex = 0,
  onSelectAlternative,
  cchTravelTimeSec = null,
  departureSec = 28800,
}: DirectionsPanelProps) {
  const [travelMode, setTravelMode] = useState<TravelMode>("all");
  const [originText, setOriginText] = useState(origin?.label ?? "");
  const [destText, setDestText] = useState(destination?.label ?? "");
  const [suggestions, setSuggestions] = useState<Suggestion[]>([]);
  const [searching, setSearching] = useState(false);
  const [hasSearched, setHasSearched] = useState(false);
  const [searchError, setSearchError] = useState<string | null>(null);
  const [locating, setLocating] = useState(false);
  const [collapsed, setCollapsed] = useState(false);
  const quickSearchControllerRef = useRef<AbortController | null>(null);
  const isDark = theme === "dark";

  // Sync input display when map click or swap updates coordinates
  useEffect(() => {
    if (origin) {
      setOriginText(origin.label ?? `${origin.lat.toFixed(5)}, ${origin.lon.toFixed(5)}`);
    } else {
      setOriginText("");
    }
  }, [origin]);

  useEffect(() => {
    if (destination) {
      setDestText(
        destination.label ?? `${destination.lat.toFixed(5)}, ${destination.lon.toFixed(5)}`
      );
    } else {
      setDestText("");
    }
  }, [destination]);

  // Debounced Photon autocomplete for the active field
  const activeQuery = activeField === "origin" ? originText : destText;
  const biasPoint: LatLon | null =
    activeField === "destination" && origin
      ? { lat: origin.lat, lon: origin.lon }
      : activeField === "origin" && destination
        ? { lat: destination.lat, lon: destination.lon }
        : null;

  useEffect(() => {
    quickSearchControllerRef.current?.abort();
    const trimmed = activeQuery.trim();
    if (trimmed.length < 2) {
      setSuggestions([]);
      setSearching(false);
      setHasSearched(false);
      setSearchError(null);
      return;
    }

    const currentLabel =
      activeField === "origin" ? origin?.label : destination?.label;
    if (currentLabel && trimmed === currentLabel) {
      setSuggestions([]);
      setSearching(false);
      setHasSearched(false);
      setSearchError(null);
      return;
    }

    const controller = new AbortController();
    setSearching(true);
    setSearchError(null);
    setHasSearched(false);

    const timer = setTimeout(async () => {
      try {
        const mapped = await fetchPhotonSuggestions(trimmed, biasPoint, controller.signal);
        setSuggestions(mapped);
        setHasSearched(true);
      } catch (err) {
        if ((err as Error)?.name !== "AbortError") {
          setSuggestions([]);
          setSearchError(activeField === "origin" ? "Unable to search places right now. Try again or click on the map." : "Unable to search places right now. Please try again.");
        }
      } finally {
        if (!controller.signal.aborted) {
          setSearching(false);
        }
      }
    }, 150);

    return () => {
      clearTimeout(timer);
      controller.abort();
    };
  }, [activeQuery, activeField, origin?.label, origin?.lat, origin?.lon, destination?.label, destination?.lat, destination?.lon]);

  const handlePickSuggestion = useCallback((s: Suggestion) => {
    const point: LocationPoint = { lat: s.lat, lon: s.lon, label: s.name };
    if (activeField === "origin") {
      onChangeOrigin(point);
      setOriginText(s.name);
      onChangeActiveField("destination");
    } else {
      onChangeDestination(point);
      setDestText(s.name);
    }
    setSuggestions([]);
    setHasSearched(false);
    setSearchError(null);
    setSearching(false);
  }, [activeField, onChangeActiveField, onChangeDestination, onChangeOrigin]);

  const handleUseYourLocation = async () => {
    setLocating(true);
    const result = await getCurrentLocation();
    setLocating(false);
    if (!result) return;

    onLocationFound?.(result.coords);
    const point: LocationPoint = {
      lat: result.coords.lat,
      lon: result.coords.lon,
      label: "Your location",
    };

    if (activeField === "origin") {
      onChangeOrigin(point);
      setOriginText("Your location");
      onChangeActiveField("destination");
    } else {
      onChangeDestination(point);
      setDestText("Your location");
    }
    setSuggestions([]);
    setHasSearched(false);
    setSearchError(null);
  };

  const handleQuickSearch = async () => {
    if (suggestions.length > 0) {
      handlePickSuggestion(suggestions[0]);
      return;
    }
    const trimmed = activeQuery.trim();
    if (trimmed.length < 2) return;

    quickSearchControllerRef.current?.abort();
    const controller = new AbortController();
    quickSearchControllerRef.current = controller;
    setSearching(true);
    setSearchError(null);
    try {
      const mapped = await fetchPhotonSuggestions(trimmed, biasPoint, controller.signal);
      setSuggestions(mapped);
      setHasSearched(true);
      if (mapped.length > 0) {
        handlePickSuggestion(mapped[0]);
      }
    } catch (err) {
      if ((err as Error)?.name !== "AbortError") {
        setSearchError(activeField === "origin" ? "Unable to search places right now. Try again or click on the map." : "Unable to search places right now. Please try again.");
      }
    } finally {
      if (!controller.signal.aborted) {
        setSearching(false);
      }
    }
  };

  const inputBaseClass = (focused: boolean) =>
    `w-full h-10 pl-3 ${focused ? "pr-9" : "pr-3"} rounded-lg text-[14px] focus:outline-none transition ${
      focused
        ? isDark
          ? "border-2 border-teal-400 bg-slate-900 text-white placeholder:text-slate-400"
          : "border-2 border-[#0f766e] bg-white text-slate-900 placeholder:text-slate-600"
        : isDark
        ? "border border-slate-600 bg-slate-900 text-slate-100 placeholder:text-slate-400"
        : "border border-slate-400 bg-white text-slate-900 placeholder:text-slate-600"
    }`;

  return (
    <aside
      className={`fixed top-0 left-0 z-30 h-[100dvh] w-screen sm:h-screen sm:w-full sm:max-w-[420px] rounded-none sm:rounded-r-[50px] shadow-2xl sm:border-r flex flex-col transition-transform duration-250 ${
        collapsed ? "-translate-x-full" : "translate-x-0"
      } ${
        isDark
          ? "bg-slate-950 border-slate-800 text-slate-100"
          : "bg-white border-slate-200 text-slate-900"
      }`}
    >
      {/* Right-edge collapse/expand tab handle (like Google Maps, desktop/tablet) */}
      <button
        type="button"
        onClick={() => setCollapsed((prev) => !prev)}
        aria-label={collapsed ? "Expand directions panel" : "Collapse directions panel"}
        title={collapsed ? "Expand panel" : "Collapse panel"}
        className={`hidden sm:flex absolute top-1/2 -translate-y-1/2 left-full w-6 h-12 rounded-r-lg shadow-md border border-l-0 items-center justify-center transition cursor-pointer ${
          isDark
            ? "bg-slate-950 border-slate-800 text-slate-300 hover:bg-slate-900"
            : "bg-white border-slate-200 text-slate-600 hover:bg-slate-50"
        }`}
      >
        <svg
          className={`w-4 h-4 transition-transform ${collapsed ? "rotate-180" : ""}`}
          viewBox="0 0 24 24"
          fill="none"
          stroke="currentColor"
          strokeWidth="2.2"
          strokeLinecap="round"
          strokeLinejoin="round"
        >
          <path d="m15 18-6-6 6-6" />
        </svg>
      </button>

      <TravelModeBar
        theme={theme}
        mode={travelMode}
        onChangeMode={setTravelMode}
        onClose={onClose}
      />

      {/* Origin & Destination Inputs */}
      <div className="px-3 sm:px-4 pt-2.5 sm:pt-3 pb-3 sm:pb-4 flex items-center gap-2 sm:gap-3">
        {/* Left route-dots indicator aligned to the two h-10 inputs */}
        <div className="flex flex-col items-center shrink-0 w-5">
          <div className="h-10 flex items-center justify-center">
            <span
              className={`w-3.5 h-3.5 rounded-full border-[1.8px] ${
                isDark ? "border-slate-200" : "border-slate-900"
              }`}
            />
          </div>

          <div className="h-3.5 flex items-center justify-center shrink-0">
            <svg
              className={`w-3 h-3.5 ${isDark ? "text-slate-300" : "text-slate-800"}`}
              viewBox="0 0 12 16"
              fill="currentColor"
            >
              <circle cx="6" cy="3" r="1.5" />
              <circle cx="6" cy="8" r="1.5" />
              <circle cx="6" cy="13" r="1.5" />
            </svg>
          </div>

          <div className="h-10 flex items-center justify-center">
            <i className="fa-solid fa-location-dot text-[18px] text-[#d93025]" />
          </div>
        </div>

        {/* Inputs */}
        <div className="flex-1 flex flex-col gap-2.5 min-w-0">
          <div className="relative">
            <input
              type="text"
              value={originText}
              onFocus={() => onChangeActiveField("origin")}
              onChange={(e) => {
                setOriginText(e.target.value);
                if (!e.target.value) onChangeOrigin(null);
              }}
              onKeyDown={(e) => {
                if (e.key === "Enter") {
                  e.preventDefault();
                  void handleQuickSearch();
                }
              }}
              placeholder="Choose starting point, or click on the map"
              className={inputBaseClass(activeField === "origin")}
            />
            {activeField === "origin" && (
              <button
                type="button"
                onClick={handleQuickSearch}
                aria-label="Search starting point"
                className={`absolute right-2.5 top-1/2 -translate-y-1/2 cursor-pointer ${
                  isDark ? "text-teal-400" : "text-[#0f766e]"
                }`}
              >
                <svg className="w-4 h-4" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2.3">
                  <circle cx="11" cy="11" r="7" />
                  <path d="m20 20-3.5-3.5" />
                </svg>
              </button>
            )}
          </div>

          <div className="relative">
            <input
              type="text"
              value={destText}
              onFocus={() => onChangeActiveField("destination")}
              onChange={(e) => {
                setDestText(e.target.value);
                if (!e.target.value) onChangeDestination(null);
              }}
              onKeyDown={(e) => {
                if (e.key === "Enter") {
                  e.preventDefault();
                  void handleQuickSearch();
                }
              }}
              placeholder="Choose destination..."
              className={inputBaseClass(activeField === "destination")}
            />
            {activeField === "destination" && (
              <button
                type="button"
                onClick={handleQuickSearch}
                aria-label="Search destination"
                className={`absolute right-2.5 top-1/2 -translate-y-1/2 cursor-pointer ${
                  isDark ? "text-teal-400" : "text-[#0f766e]"
                }`}
              >
                <svg className="w-4 h-4" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2.3">
                  <circle cx="11" cy="11" r="7" />
                  <path d="m20 20-3.5-3.5" />
                </svg>
              </button>
            )}
          </div>
        </div>

        {/* Swap button */}
        <button
          type="button"
          onClick={onSwap}
          aria-label="Swap starting point and destination"
          title="Reverse starting point and destination"
          className={`p-2 rounded-full transition cursor-pointer shrink-0 ${
            isDark
              ? "text-slate-200 hover:bg-slate-800"
              : "text-slate-800 hover:bg-slate-100"
          }`}
        >
          <svg
            className="w-5 h-5"
            viewBox="0 0 24 24"
            fill="none"
            stroke="currentColor"
            strokeWidth="2.2"
            strokeLinecap="round"
            strokeLinejoin="round"
          >
            <path d="M7 16V4M7 4 3 8M7 4l4 4M17 8v12m0 0 4-4m-4 4-4-4" />
          </svg>
        </button>
      </div>

      {/* Elevated Your location (origin only) + Autocomplete Suggestions card */}
      {(activeField === "origin" ||
        suggestions.length > 0 ||
        searching ||
        Boolean(searchError) ||
        (hasSearched && activeQuery.trim().length >= 2)) && (
        <div
          className={`border-y shadow-[0_4px_14px_rgba(0,0,0,0.08)] ${
            isDark
              ? "bg-slate-950 border-slate-800"
              : "bg-white border-slate-200"
          }`}
        >
          {activeField === "origin" && (
            <button
              type="button"
              onClick={handleUseYourLocation}
              disabled={locating}
              className={`w-full px-5 py-3 flex items-center gap-3.5 text-[14px] font-medium transition cursor-pointer disabled:opacity-60 ${
                isDark ? "hover:bg-slate-900 text-slate-100" : "hover:bg-slate-50 text-slate-900"
              }`}
            >
              <span
                className={`w-9 h-9 rounded-full flex items-center justify-center shrink-0 ${
                  isDark ? "bg-sky-500/20 text-sky-300" : "bg-[#d4f3f9] text-[#00576b]"
                }`}
              >
                <svg
                  className={`w-5 h-5 ${locating ? "animate-pulse" : ""}`}
                  viewBox="0 0 24 24"
                  fill="none"
                  stroke="currentColor"
                  strokeWidth="2"
                  strokeLinecap="round"
                  strokeLinejoin="round"
                >
                  <circle cx="12" cy="12" r="2.5" fill="currentColor" />
                  <circle cx="12" cy="12" r="6.5" />
                  <path d="M12 2v3M12 19v3M2 12h3M19 12h3" />
                </svg>
              </span>
              <span>{locating ? "Locating..." : "Your location"}</span>
            </button>
          )}

          {suggestions.length > 0 && (
            <div
              className={`${activeField === "origin" ? "border-t" : ""} max-h-64 overflow-y-auto no-scrollbar ${
                isDark ? "border-slate-800" : "border-slate-100"
              }`}
            >
              {suggestions.map((s) => (
                <button
                  key={s.id}
                  type="button"
                  onClick={() => handlePickSuggestion(s)}
                  className={`w-full text-left px-5 py-3 flex items-start gap-3.5 transition cursor-pointer border-b last:border-b-0 ${
                    isDark
                      ? "border-slate-800/80 hover:bg-slate-900"
                      : "border-slate-100 hover:bg-slate-50"
                  }`}
                >
                  <svg
                    className={`w-5 h-5 mt-0.5 shrink-0 ${
                      isDark ? "text-slate-400" : "text-slate-700"
                    }`}
                    viewBox="0 0 24 24"
                    fill="none"
                    stroke="currentColor"
                    strokeWidth="2"
                  >
                    <path d="M20 10c0 6-8 12-8 12s-8-6-8-12a8 8 0 0 1 16 0Z" />
                    <circle cx="12" cy="10" r="3" />
                  </svg>
                  <div className="min-w-0">
                    <div
                      className={`text-sm font-semibold truncate ${
                        isDark ? "text-white" : "text-black"
                      }`}
                    >
                      {s.name}
                    </div>
                    {s.subtitle && (
                      <div
                        className={`text-xs mt-0.5 truncate ${
                          isDark ? "text-slate-300" : "text-slate-700"
                        }`}
                      >
                        {s.subtitle}
                      </div>
                    )}
                  </div>
                </button>
              ))}
            </div>
          )}

          {searching && suggestions.length === 0 && (
            <div
              className={`px-5 py-3 text-xs flex items-center gap-2.5 ${
                activeField === "origin" ? "border-t" : ""
              } ${
                isDark
                  ? "border-slate-800 text-slate-300"
                  : "border-slate-100 text-slate-600"
              }`}
            >
              <span className="w-3.5 h-3.5 rounded-full border-2 border-current border-t-transparent animate-spin shrink-0" />
              <span>Searching places...</span>
            </div>
          )}

          {!searching && searchError && suggestions.length === 0 && (
            <div
              className={`px-5 py-3 text-xs ${
                activeField === "origin" ? "border-t" : ""
              } ${
                isDark
                  ? "border-slate-800 text-rose-300"
                  : "border-slate-100 text-rose-600"
              }`}
            >
              {searchError}
            </div>
          )}

          {!searching &&
            !searchError &&
            hasSearched &&
            suggestions.length === 0 &&
            activeQuery.trim().length >= 2 && (
              <div
                className={`px-5 py-3 text-xs ${
                  activeField === "origin" ? "border-t" : ""
                } ${
                  isDark
                    ? "border-slate-800 text-slate-400"
                    : "border-slate-100 text-slate-500"
                }`}
              >
                No places found for &ldquo;{activeQuery.trim()}&rdquo;. Try another name
                {activeField === "origin" ? " or click on the map." : "."}
              </div>
            )}
        </div>
      )}

      {/* Route Alternatives & Turn-by-Turn Directions */}
      {suggestions.length === 0 && alternatives.length > 0 && (
        <div
          className={`flex-1 flex flex-col min-h-0 border-t ${
            isDark ? "border-slate-800" : "border-slate-200"
          }`}
        >
          {/* Route Option Cards */}
          <div
            className={`divide-y ${
              isDark ? "divide-slate-800" : "divide-slate-100"
            }`}
          >
            {alternatives.map((alt, idx) => {
              const isSelected = idx === selectedAltIndex;
              const durSec = !isSelected
                ? alt.durationSec
                : idx === 0 && cchTravelTimeSec != null
                  ? cchTravelTimeSec
                  : alt.durationSec * timeDependentMultiplier(departureSec, idx);
              return (
                <button
                  key={`${alt.summary}-${idx}`}
                  type="button"
                  onClick={() => onSelectAlternative?.(idx)}
                  className={`w-full text-left px-4 py-3 flex items-center justify-between gap-3 transition cursor-pointer border-l-4 ${
                    isSelected
                      ? isDark
                        ? "border-l-sky-400 bg-sky-950/35"
                        : "border-l-sky-600 bg-sky-50/70"
                      : isDark
                        ? "border-l-transparent hover:bg-slate-900"
                        : "border-l-transparent hover:bg-slate-50"
                  }`}
                >
                  <div className="min-w-0">
                    <div
                      className={`text-sm font-semibold truncate ${
                        isDark ? "text-slate-100" : "text-slate-900"
                      }`}
                    >
                      {alt.summary}
                    </div>
                    <div
                      className={`text-xs mt-0.5 ${
                        isDark ? "text-slate-400" : "text-slate-500"
                      }`}
                    >
                      {idx === 0 ? "Fastest via CATCHUp TD-CCH" : "Alternative corridor"}
                    </div>
                  </div>
                  <div className="text-right shrink-0">
                    <div
                      className={`text-sm font-semibold ${
                        isSelected
                          ? isDark
                            ? "text-sky-300"
                            : "text-sky-700"
                          : isDark
                            ? "text-slate-200"
                            : "text-slate-800"
                      }`}
                    >
                      {formatDur(durSec)}
                    </div>
                    <div
                      className={`text-xs ${
                        isDark ? "text-slate-400" : "text-slate-500"
                      }`}
                    >
                      {formatDist(alt.distanceMeters)}
                    </div>
                  </div>
                </button>
              );
            })}
          </div>

          {/* Turn-by-Turn Steps */}
          {alternatives[selectedAltIndex]?.steps?.length > 0 && (
            <div
              className={`flex-1 overflow-y-auto no-scrollbar rounded-br-[50px] border-t px-4 pt-2 pb-8 ${
                isDark ? "border-slate-800" : "border-slate-200"
              }`}
            >
              <div
                className={`text-[11px] font-semibold uppercase tracking-wide py-1.5 ${
                  isDark ? "text-slate-400" : "text-slate-500"
                }`}
              >
                Turn-by-turn directions
              </div>
              <ol className={`divide-y ${isDark ? "divide-slate-800" : "divide-slate-100"}`}>
                {alternatives[selectedAltIndex].steps.map((step, sIdx) => (
                  <li key={sIdx} className="py-2.5 flex items-start justify-between gap-3">
                    <div className="flex items-start gap-2.5 min-w-0">
                      <span
                        className={`mt-0.5 w-5 h-5 rounded-full text-[11px] font-mono flex items-center justify-center shrink-0 ${
                          isDark
                            ? "bg-slate-800 text-slate-300"
                            : "bg-slate-100 text-slate-700"
                        }`}
                      >
                        {sIdx + 1}
                      </span>
                      <span
                        className={`text-xs leading-relaxed ${
                          isDark ? "text-slate-200" : "text-slate-800"
                        }`}
                      >
                        {step.instruction}
                      </span>
                    </div>
                    {step.distanceMeters > 0 && (
                      <span
                        className={`text-[11px] font-mono shrink-0 ${
                          isDark ? "text-slate-400" : "text-slate-500"
                        }`}
                      >
                        {formatDist(step.distanceMeters)}
                      </span>
                    )}
                  </li>
                ))}
              </ol>
            </div>
          )}
        </div>
      )}
    </aside>
  );
}
