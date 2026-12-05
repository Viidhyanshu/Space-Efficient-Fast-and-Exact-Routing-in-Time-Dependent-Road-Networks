#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")" && pwd)"

echo "Building RouteWise C++20 CATCHUp backend..."
(cd "$ROOT_DIR/backend" && make all)

echo "Starting CATCHUp routing server on http://localhost:8080..."
"$ROOT_DIR/backend/bin/routing_engine" --port 8080 --grid 12 12 &
BACKEND_PID=$!

cleanup() {
  echo "Stopping backend (PID $BACKEND_PID)..."
  kill "$BACKEND_PID" 2>/dev/null || true
}
trap cleanup EXIT INT TERM

echo "Starting RouteWise Next.js frontend on http://localhost:3000..."
cd "$ROOT_DIR/frontend"
npm run dev
