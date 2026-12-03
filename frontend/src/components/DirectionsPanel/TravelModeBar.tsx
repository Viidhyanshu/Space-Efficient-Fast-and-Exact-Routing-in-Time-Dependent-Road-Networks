"use client";

import type { MapTheme } from "@/components/ThemeToggle";

export type TravelMode = "all" | "car" | "motorcycle" | "transit" | "walk" | "bike";

export interface TravelModeBarProps {
  theme: MapTheme;
  mode: TravelMode;
  onChangeMode: (mode: TravelMode) => void;
  onClose: () => void;
}

const MODES: Array<{ id: TravelMode; label: string }> = [
  { id: "all", label: "Best route" },
  { id: "car", label: "Driving" },
  { id: "motorcycle", label: "Two-wheeler" },
  { id: "transit", label: "Transit" },
  { id: "walk", label: "Walking" },
  { id: "bike", label: "Cycling" },
];

function ModeIcon({ id }: { id: TravelMode }) {
  switch (id) {
    case "all":
      return (
        <svg className="w-4 h-4" viewBox="0 0 24 24" fill="currentColor">
          <path d="M12 2.2 21.8 12 12 21.8 2.2 12 12 2.2Zm-2.5 12.3h1.5v-2.8h3.7l-1.8 1.8 1.1 1.1 3.6-3.6-3.6-3.6-1.1 1.1 1.8 1.8h-4.2a1 1 0 0 0-1 1v3.2Z" />
        </svg>
      );
    case "car":
      return (
        <svg className="w-4 h-4" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" strokeLinecap="round" strokeLinejoin="round">
          <path d="M19 17h2c.6 0 1-.4 1-1v-3c0-.9-.7-1.7-1.5-1.9C18.7 10.6 16 10 16 10s-1.3-1.4-2.2-2.3c-.5-.4-1.1-.7-1.8-.7H5c-.6 0-1.1.4-1.4.9l-1.4 2.9A3.7 3.7 0 0 0 2 12v4c0 .6.4 1 1 1h2" />
          <circle cx="7" cy="17" r="2" />
          <path d="M9 17h6" />
          <circle cx="17" cy="17" r="2" />
        </svg>
      );
    case "motorcycle":
      return (
        <svg className="w-4 h-4" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" strokeLinecap="round" strokeLinejoin="round">
          <circle cx="5.5" cy="17" r="3" />
          <circle cx="18.5" cy="17" r="3" />
          <path d="M15 6h3l2 5h-4l-3-5h-3l-2 6H5" />
        </svg>
      );
    case "transit":
      return (
        <svg className="w-4 h-4" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" strokeLinecap="round" strokeLinejoin="round">
          <rect x="5" y="3" width="14" height="14" rx="3" />
          <path d="M5 11h14M8 21l2-4M16 21l-2-4" />
          <circle cx="8.5" cy="14" r="1" fill="currentColor" />
          <circle cx="15.5" cy="14" r="1" fill="currentColor" />
        </svg>
      );
    case "walk":
      return (
        <svg className="w-4 h-4" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" strokeLinecap="round" strokeLinejoin="round">
          <circle cx="13" cy="4.5" r="1.5" fill="currentColor" />
          <path d="m10 21 2-6 3 3v3M9 12l3-3 3 2 2 1M12 9l-2 6-3 2" />
        </svg>
      );
    case "bike":
      return (
        <svg className="w-4 h-4" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" strokeLinecap="round" strokeLinejoin="round">
          <circle cx="5.5" cy="17.5" r="3.5" />
          <circle cx="18.5" cy="17.5" r="3.5" />
          <path d="M15 6a1 1 0 1 0 0-2 1 1 0 0 0 0 2Zm-3 11.5V14l-3-3 4-3 2 3h2" />
        </svg>
      );
  }
}

export default function TravelModeBar({
  theme,
  mode,
  onChangeMode,
  onClose,
}: TravelModeBarProps) {
  const isDark = theme === "dark";

  return (
    <div
      className={`flex items-center justify-between px-3 pt-3 pb-2 border-b ${
        isDark ? "border-slate-800" : "border-slate-200"
      }`}
    >
      <div className="flex items-center gap-1">
        {MODES.map((m) => {
          const active = mode === m.id;
          return (
            <button
              key={m.id}
              type="button"
              onClick={() => onChangeMode(m.id)}
              title={m.label}
              aria-label={m.label}
              className={`px-3 py-1.5 rounded-full transition cursor-pointer ${
                active
                  ? isDark
                    ? "bg-sky-500/25 text-sky-300"
                    : "bg-sky-100 text-slate-900"
                  : isDark
                  ? "text-slate-400 hover:bg-slate-800 hover:text-slate-200"
                  : "text-slate-600 hover:bg-slate-100 hover:text-slate-900"
              }`}
            >
              <ModeIcon id={m.id} />
            </button>
          );
        })}
      </div>

      <button
        type="button"
        onClick={onClose}
        aria-label="Close directions"
        title="Close directions"
        className={`p-1.5 rounded-full transition cursor-pointer ${
          isDark
            ? "text-slate-400 hover:bg-slate-800 hover:text-slate-100"
            : "text-slate-600 hover:bg-slate-100 hover:text-slate-900"
        }`}
      >
        <svg className="w-5 h-5" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
          <path d="M18 6 6 18M6 6l12 12" />
        </svg>
      </button>
    </div>
  );
}
