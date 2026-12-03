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
