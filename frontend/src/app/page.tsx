"use client";

import dynamic from "next/dynamic";
import { useState } from "react";
import { ThemeToggle, type MapTheme } from "@/components/ThemeToggle";

const RoutingMap = dynamic(
  () => import("@/components/RoutingMap").then((mod) => mod.RoutingMap),
  {
    ssr: false,
    loading: () => (
      <div className="w-full h-full bg-black flex items-center justify-center text-sm text-slate-400">
        Loading map…
      </div>
    ),
  }
);

export default function Home() {
  const [theme, setTheme] = useState<MapTheme>("dark");

  return (
    <main className="relative w-screen h-screen overflow-hidden">
      <ThemeToggle
        theme={theme}
        onToggle={() => setTheme((prev) => (prev === "dark" ? "light" : "dark"))}
      />
      <RoutingMap theme={theme} />
    </main>
  );
}
