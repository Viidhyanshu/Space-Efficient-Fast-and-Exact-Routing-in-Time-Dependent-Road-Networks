"use client";

import type { MapTheme } from "@/components/ThemeToggle";

export type TravelMode = "car";

export interface TravelModeBarProps {
  theme: MapTheme;
  mode: TravelMode;
  onChangeMode: (mode: TravelMode) => void;
  onClose: () => void;
}

export default function TravelModeBar({
  theme,
  mode,
  onChangeMode,
  onClose,
}: TravelModeBarProps) {
  const isDark = theme === "dark";
  const active = mode === "car";

  return (
    <div className="px-4 pt-3 pb-2">
      <div className="flex items-center justify-between">
        <button
          type="button"
          onClick={() => onChangeMode("car")}
          title="Driving"
          aria-label="Driving"
          className={`px-4 py-1.5 rounded-full transition cursor-pointer ${
            active
              ? isDark
                ? "bg-sky-500/25 text-sky-300"
                : "bg-[#c2e7ff] text-slate-900"
              : isDark
              ? "text-slate-400 hover:bg-slate-800 hover:text-slate-200"
              : "text-slate-600 hover:bg-slate-100 hover:text-slate-900"
          }`}
        >
          <svg
            className="w-6 h-6"
            viewBox="0 0 24 24"
            fill="none"
            stroke="currentColor"
            strokeWidth="2"
            strokeLinecap="round"
            strokeLinejoin="round"
          >
            <path d="M19 17h2c.6 0 1-.4 1-1v-3c0-.9-.7-1.7-1.5-1.9C18.7 10.6 16 10 16 10s-1.3-1.4-2.2-2.3c-.5-.4-1.1-.7-1.8-.7H5c-.6 0-1.1.4-1.4.9l-1.4 2.9A3.7 3.7 0 0 0 2 12v4c0 .6.4 1 1 1h2" />
            <circle cx="7" cy="17" r="2" />
            <path d="M9 17h6" />
            <circle cx="17" cy="17" r="2" />
          </svg>
        </button>

        <button
          type="button"
          onClick={onClose}
          aria-label="Close directions"
          title="Close directions"
          className={`p-1.5 rounded-full transition cursor-pointer ${
            isDark
              ? "text-slate-400 hover:bg-slate-800 hover:text-slate-100"
              : "text-slate-700 hover:bg-slate-100 hover:text-slate-950"
          }`}
        >
          <svg className="w-5 h-5" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2.2">
            <path d="M18 6 6 18M6 6l12 12" />
          </svg>
        </button>
      </div>

      {/* Subtle Google Maps style progress/divider bar under active mode */}
      <div
        className={`mt-2 h-1 w-full rounded-full ${
          isDark ? "bg-slate-800" : "bg-slate-200"
        }`}
      />
    </div>
  );
}
