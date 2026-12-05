export interface LatLon {
  lat: number;
  lon: number;
}

export interface TimePoint {
  departureTime: number;
  travelTime: number;
}

export interface RoadNode extends LatLon {
  id: number;
  label?: string;
}

export interface RoadArc {
  id: number;
  from: number;
  to: number;
  profile?: TimePoint[];
}

export interface RouteStep {
  instruction: string;
  roadName: string;
  maneuverType: string;
  modifier?: string;
  distanceMeters: number;
  durationSec: number;
}

export interface AlternativeRoute {
  summary: string;
  distanceMeters: number;
  durationSec: number;
  coordinates: [number, number][];
  steps: RouteStep[];
}
