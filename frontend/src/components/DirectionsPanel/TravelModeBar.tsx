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
      return <i className="fa-solid fa-diamond-turn-right text-[22px]" />;
    case "car":
      return <i className="fa-solid fa-car text-[22px]" />;
    case "motorcycle":
      return <i className="fa-solid fa-motorcycle text-[22px]" />;
    case "transit":
      return <i className="fa-solid fa-train-subway text-[22px]" />;
    case "walk":
      return <i className="fa-solid fa-person-walking text-[22px]" />;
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
    <div className="pt-3.5 sm:pt-5 pb-2 px-3 sm:pl-4 sm:pr-7">
      <div className="relative flex items-center justify-center pr-8">
        <div className="flex items-center justify-center gap-2.5 sm:gap-1.5">
          {MODES.map((m) => {
            const active = mode === m.id;
            return (
              <button
                key={m.id}
                type="button"
                onClick={() => onChangeMode(m.id)}
                title={m.label}
                aria-label={m.label}
                className={`inline-flex items-center justify-center leading-none px-3 sm:px-4 py-1.5 sm:py-2 rounded-full transition cursor-pointer ${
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
          className={`absolute right-0 p-1.5 rounded-full transition cursor-pointer ${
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
    </div>
  );
}
