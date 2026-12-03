"use client";

import type { MapTheme } from "@/components/ThemeToggle";

export type TravelMode = "all" | "car" | "motorcycle" | "transit" | "walk";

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
];

function ModeIcon({ id }: { id: TravelMode }) {
  switch (id) {
    case "all":
      return <i className="fa-solid fa-diamond-turn-right text-[20px]" />;
    case "car":
      return <i className="fa-solid fa-car text-[20px]" />;
    case "motorcycle":
      return <i className="fa-solid fa-motorcycle text-[20px]" />;
    case "transit":
      return <i className="fa-solid fa-train-subway text-[20px]" />;
    case "walk":
      return <i className="fa-solid fa-person-walking text-[20px]" />;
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
    <div className="px-4 pt-3 pb-2">
      <div className="flex items-center justify-between">
        <div className="flex items-center gap-2">
          {MODES.map((m) => {
            const active = mode === m.id;
            return (
              <button
                key={m.id}
                type="button"
                onClick={() => onChangeMode(m.id)}
                title={m.label}
                aria-label={m.label}
                className={`px-4 py-2 rounded-full transition cursor-pointer ${
                  active
                    ? isDark
                      ? "bg-sky-500/25 text-sky-300"
                      : "bg-[#b2e5ef] text-slate-900"
                    : isDark
                    ? "text-slate-300 hover:bg-slate-800 hover:text-white"
                    : "text-slate-800 hover:bg-slate-100 hover:text-black"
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
              : "text-slate-700 hover:bg-slate-100 hover:text-slate-950"
          }`}
        >
          <svg className="w-6 h-6" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2.2">
            <path d="M18 6 6 18M6 6l12 12" />
          </svg>
        </button>
      </div>

      {/* Subtle Google Maps style divider bar under active mode */}
      <div
        className={`mt-2 h-1 w-full rounded-full ${
          isDark ? "bg-slate-800" : "bg-slate-200"
        }`}
      />
    </div>
  );
}
