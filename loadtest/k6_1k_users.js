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
    http_req_duration: ["p(95)<200", "p(99)<500"],
  },
};

const BASE = __ENV.GATEWAY_URL || "http://localhost:8090";
const NUM_NODES = parseInt(__ENV.NUM_NODES || "3633", 10);

function randomNode() {
  return Math.floor(Math.random() * NUM_NODES);
}

export default function () {
  const src = randomNode();
  let dst = randomNode();
  if (dst === src) {
    dst = (dst + 1) % NUM_NODES;
  }

  const params = {
    headers: {
      "X-Session-Token": `vu-${__VU}`,
    },
  };

  const roll = Math.random();
  let res;
  if (roll < 0.7) {
    const dep = Math.floor(Math.random() * 86400);
    res = http.get(`${BASE}/api/route?src=${src}&dst=${dst}&dep=${dep}`, params);
  } else if (roll < 0.9) {
    res = http.get(`${BASE}/api/profile?src=${src}&dst=${dst}`, params);
  } else {
    res = http.get(`${BASE}/api/interval?src=${src}&dst=${dst}&start=25200&end=36000`, params);
  }

  check(res, {
    "status is 200": (r) => r.status === 200,
  });
  sleep(0.5 + Math.random() * 1.5);
}
