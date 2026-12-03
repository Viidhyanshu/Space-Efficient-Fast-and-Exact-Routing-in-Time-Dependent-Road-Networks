import { NextResponse } from "next/server";
import { getDemoNetwork } from "@/lib/demoNetwork";

const BACKEND_URL = process.env.CATCHUP_BACKEND_URL;

export async function GET() {
  if (BACKEND_URL) {
    try {
      const res = await fetch(`${BACKEND_URL}/network`, { cache: "no-store" });
      if (res.ok) {
        const data = await res.json();
        return NextResponse.json({ ...data, mode: "backend" });
      }
    } catch {
      // Fall back to demo network if C++ backend is not running
    }
  }

  return NextResponse.json(getDemoNetwork());
}
