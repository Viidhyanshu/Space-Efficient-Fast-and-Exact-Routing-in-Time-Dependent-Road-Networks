"use client";

import type { MapTheme } from "@/components/ThemeToggle";

export interface ZoomControlsProps {
  theme: MapTheme;
  onZoomIn: () => void;
  onZoomOut: () => void;
}

export default function ZoomControls({
  theme,
  onZoomIn,
  onZoomOut,
}: ZoomControlsProps) {
  const isDark = theme === "dark";

  return (
    <div
      className={`flex flex-col rounded-xl shadow-md border overflow-hidden backdrop-blur-md ${
        isDark
          ? "bg-slate-900/90 border-slate-700 text-slate-100"
          : "bg-white/95 border-slate-200 text-slate-800"
      }`}
    >
      <button
        type="button"
        onClick={onZoomIn}
        aria-label="Zoom in"
        title="Zoom in"
        className={`w-9 h-9 flex items-center justify-center transition cursor-pointer ${
          isDark ? "hover:bg-slate-800" : "hover:bg-slate-100"
        }`}
      >
        <svg
          className="w-4 h-4"
          viewBox="0 0 24 24"
          fill="none"
          stroke="currentColor"
          strokeWidth="2.4"
          strokeLinecap="round"
        >
          <path d="M12 5v14M5 12h14" />
        </svg>
      </button>

      <div className={`h-px w-full ${isDark ? "bg-slate-700" : "bg-slate-200"}`} />

      <button
        type="button"
        onClick={onZoomOut}
        aria-label="Zoom out"
        title="Zoom out"
        className={`w-9 h-9 flex items-center justify-center transition cursor-pointer ${
          isDark ? "hover:bg-slate-800" : "hover:bg-slate-100"
        }`}
      >
        <svg
          className="w-4 h-4"
          viewBox="0 0 24 24"
          fill="none"
          stroke="currentColor"
          strokeWidth="2.4"
          strokeLinecap="round"
        >
          <path d="M5 12h14" />
        </svg>
      </button>
    </div>
  );
}
