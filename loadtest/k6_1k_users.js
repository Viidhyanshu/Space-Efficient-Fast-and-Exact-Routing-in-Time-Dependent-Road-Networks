import http from "k6/http";
import { check, sleep } from "k6";

export const options = {
  stages: [
    { duration: "30s", target: 100 },
    { duration: "1m", target: 500 },
    { duration: "2m", target: 1000 },
    { duration: "30s", target: 0 },
  ],
  thresholds: {
    http_req_failed: ["rate<0.01"],
    http_req_duration: ["p(95)<200"],
  },
};

const BASE = __ENV.GATEWAY_URL || "http://localhost:8090";

export default function () {
  const roll = Math.random();
  let res;
  if (roll < 0.7) {
    const dep = Math.floor(Math.random() * 86400);
    res = http.get(`${BASE}/api/route?src=0&dst=35&dep=${dep}`);
  } else if (roll < 0.9) {
    res = http.get(`${BASE}/api/profile?src=0&dst=35`);
  } else {
    res = http.get(`${BASE}/api/interval?src=0&dst=35&start=25200&end=36000`);
  }

  check(res, {
    "status is 200 or 429": (r) => r.status === 200 || r.status === 429,
  });
  sleep(0.5 + Math.random() * 1.5);
}
