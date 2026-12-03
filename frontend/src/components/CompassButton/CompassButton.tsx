"use client";

import type { MapTheme } from "@/components/ThemeToggle";

export interface CompassButtonProps {
  theme: MapTheme;
  bearing: number;
  onResetNorth: () => void;
}

export default function CompassButton({
  theme,
  bearing,
  onResetNorth,
}: CompassButtonProps) {
  const isDark = theme === "dark";

  return (
    <button
      type="button"
      onClick={onResetNorth}
      aria-label="Reset map orientation to North"
      title="Reset bearing to North"
      className={`fixed top-4 right-3 z-20 w-9 h-9 flex items-center justify-center rounded-xl shadow-md border backdrop-blur-md transition cursor-pointer ${
        isDark
          ? "bg-slate-900/90 border-slate-700 text-slate-100 hover:bg-slate-800"
          : "bg-white/95 border-slate-200 text-slate-800 hover:bg-slate-100"
      }`}
    >
      <svg
        className="w-5 h-5 transition-transform duration-100"
        style={{ transform: `rotate(${-bearing}deg)` }}
        viewBox="0 0 24 24"
        fill="none"
      >
        {/* North needle (red) */}
        <polygon points="12,3 15,12 12,10.5 9,12" fill="#ef4444" />
        {/* South needle */}
        <polygon
          points="12,21 15,12 12,13.5 9,12"
          fill={isDark ? "#94a3b8" : "#64748b"}
        />
        <circle cx="12" cy="12" r="1.2" fill={isDark ? "#f8fafc" : "#0f172a"} />
      </svg>
    </button>
  );
}
