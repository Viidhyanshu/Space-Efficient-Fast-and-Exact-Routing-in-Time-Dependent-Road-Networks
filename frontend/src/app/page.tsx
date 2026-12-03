"use client";

import { useState } from "react";
import { RoutingMap } from "@/components/RoutingMap";
import { ThemeToggle, type MapTheme } from "@/components/ThemeToggle";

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
