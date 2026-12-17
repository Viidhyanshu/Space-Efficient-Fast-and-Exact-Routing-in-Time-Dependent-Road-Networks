"use client";

import { useEffect, useRef, useState } from "react";
import type { LatLon } from "@/types/routing";
import type { MapTheme } from "@/components/ThemeToggle";

export interface SearchResult extends LatLon {
  id: string;
  name: string;
  subtitle: string;
}

export interface SearchBarProps {
  theme: MapTheme;
  onSelectLocation: (location: LatLon & { label?: string }) => void;
  onDirectionsClick?: () => void;
}

const searchCache = new Map<string, SearchResult[]>();

export default function SearchBar({
  theme,
  onSelectLocation,
  onDirectionsClick,
}: SearchBarProps) {
  const [query, setQuery] = useState("");
  const [results, setResults] = useState<SearchResult[]>([]);
  const [searching, setSearching] = useState(false);
  const [open, setOpen] = useState(false);
  const containerRef = useRef<HTMLDivElement | null>(null);
  const isDark = theme === "dark";

  // Close dropdown when clicking outside
  useEffect(() => {
    const handleClickOutside = (e: MouseEvent) => {
      if (containerRef.current && !containerRef.current.contains(e.target as Node)) {
        setOpen(false);
      }
    };
    document.addEventListener("mousedown", handleClickOutside);
    return () => document.removeEventListener("mousedown", handleClickOutside);
  }, []);

  // Debounced geocoding search
  useEffect(() => {
    const trimmed = query.trim();
    if (trimmed.length < 2) {
      setResults([]);
      return;
    }

    const cached = searchCache.get(trimmed.toLowerCase());
    if (cached) {
      setResults(cached);
      setOpen(cached.length > 0);
      return;
    }

    const controller = new AbortController();
    const timer = setTimeout(async () => {
      setSearching(true);
      try {
        const res = await fetch(
          `/api/geocode?q=${encodeURIComponent(trimmed)}`,
          { signal: controller.signal }
        );
        if (!res.ok) return;
        const data = (await res.json()) as { results?: SearchResult[] };
        const mapped = data.results ?? [];
        if (mapped.length > 0) {
          searchCache.set(trimmed.toLowerCase(), mapped);
        }
        setResults(mapped);
        setOpen(mapped.length > 0);
      } catch {
        // Ignore aborted or network errors
      } finally {
        setSearching(false);
      }
    }, 150);

    return () => {
      clearTimeout(timer);
      controller.abort();
    };
  }, [query]);

  const handleSelect = (item: SearchResult) => {
    setQuery(item.name);
    setOpen(false);
    onSelectLocation({ lat: item.lat, lon: item.lon, label: item.name });
  };

  const handleSubmit = (e: React.FormEvent) => {
    e.preventDefault();
    if (results.length > 0) {
      handleSelect(results[0]);
    }
  };

  return (
    <div
      ref={containerRef}
      className="fixed top-3 left-3 sm:top-4 sm:left-4 z-20 w-[calc(100vw-5.5rem)] sm:w-[calc(100vw-5rem)] max-w-[380px]"
    >
      <form
        onSubmit={handleSubmit}
        className={`flex items-center gap-2.5 h-12 pl-4 pr-3.5 rounded-full shadow-md border backdrop-blur-md transition ${
          isDark
            ? "bg-slate-900/90 border-slate-700 text-slate-100"
            : "bg-white/95 border-slate-200 text-slate-800"
        }`}
      >
        {/* Left RouteWise logo */}
        <i
          className={`fa-solid fa-arrows-turn-to-dots text-[18px] shrink-0 ${
            isDark ? "text-teal-400" : "text-[#0f766e]"
          }`}
          aria-hidden="true"
        />

        {/* Search Input */}
        <input
          type="text"
          value={query}
          onFocus={() => results.length > 0 && setOpen(true)}
          onChange={(e) => setQuery(e.target.value)}
          placeholder="Search RouteWise"
          className={`flex-1 bg-transparent text-sm focus:outline-none min-w-0 ${
            isDark
              ? "placeholder:text-slate-400 text-slate-100"
              : "placeholder:text-slate-500 text-slate-800"
          }`}
        />

        {/* Clear button when query is non-empty */}
        {query && (
          <button
            type="button"
            onClick={() => {
              setQuery("");
              setResults([]);
              setOpen(false);
            }}
            aria-label="Clear search"
            className={`p-1 rounded-full transition cursor-pointer ${
              isDark ? "text-slate-400 hover:bg-slate-800" : "text-slate-500 hover:bg-slate-100"
            }`}
          >
            <svg className="w-4 h-4" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
              <path d="M18 6 6 18M6 6l12 12" />
            </svg>
          </button>
        )}

        {/* Search icon */}
        <button
          type="submit"
          aria-label="Search"
          className={`p-1.5 rounded-full transition cursor-pointer ${
            isDark ? "text-slate-300 hover:bg-slate-800" : "text-slate-600 hover:bg-slate-100"
          }`}
        >
          <svg
            className={`w-5 h-5 ${searching ? "animate-pulse text-sky-500" : ""}`}
            viewBox="0 0 24 24"
            fill="none"
            stroke="currentColor"
            strokeWidth="2.1"
            strokeLinecap="round"
            strokeLinejoin="round"
          >
            <circle cx="11" cy="11" r="7" />
            <path d="m20 20-3.5-3.5" />
          </svg>
        </button>

        {/* Directions diamond button */}
        <button
          type="button"
          onClick={onDirectionsClick}
          aria-label="Directions"
          title="Directions"
          className="w-8 h-8 flex items-center justify-center rounded-full hover:opacity-90 transition cursor-pointer shrink-0"
        >
          <i className="fa-solid fa-diamond-turn-right text-[22px] text-[#0f766e]" />
        </button>
      </form>

      {/* Autocomplete dropdown */}
      {open && results.length > 0 && (
        <div
          className={`mt-2 rounded-2xl shadow-xl border backdrop-blur-md overflow-hidden ${
            isDark
              ? "bg-slate-900/95 border-slate-700 text-slate-100"
              : "bg-white/95 border-slate-200 text-slate-800"
          }`}
        >
          {results.map((item) => (
            <button
              key={item.id}
              type="button"
              onClick={() => handleSelect(item)}
              className={`w-full text-left px-4 py-3 flex items-start gap-3.5 transition cursor-pointer border-b last:border-b-0 ${
                isDark
                  ? "border-slate-800 hover:bg-slate-800/80"
                  : "border-slate-100 hover:bg-slate-50"
              }`}
            >
              <svg
                className="w-5 h-5 mt-0.5 shrink-0 text-rose-500"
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
                  {item.name}
                </div>
                {item.subtitle && (
                  <div
                    className={`text-xs mt-0.5 truncate ${
                      isDark ? "text-slate-300" : "text-slate-700"
                    }`}
                  >
                    {item.subtitle}
                  </div>
                )}
              </div>
            </button>
          ))}
        </div>
      )}
    </div>
  );
}
