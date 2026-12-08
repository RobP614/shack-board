import { serveFeed } from "./cache";
import { CORS, errorResponse, jsonResponse } from "./http";
import { parseLatLon } from "./geo";
import { WX_TTL_S, fetchWx, type Units } from "./feeds/wx";
import { ALERTS_TTL_S, dropEnded, fetchAlerts } from "./feeds/alerts";
import { BANDS_TTL_S, fetchBands } from "./feeds/bands";
import { SPACE_TTL_S, fetchSpace } from "./feeds/space";
import { FIRMWARE_TTL_S, dropNow, fetchManifest, type Channel } from "./firmware";

type Env = Cloudflare.Env;

const ENDPOINTS = ["/v1/wx?lat&lon&units=us|si", "/v1/alerts?lat&lon", "/v1/bands", "/v1/space", "/v1/firmware/beta.json", "/v1/firmware/stable.json"];

export default {
  async fetch(request: Request, env: Env, ctx: ExecutionContext): Promise<Response> {
    if (request.method === "OPTIONS") {
      return new Response(null, { status: 204, headers: { ...CORS, "access-control-allow-methods": "GET, HEAD, OPTIONS" } });
    }
    if (request.method !== "GET" && request.method !== "HEAD") return errorResponse(405, "method not allowed");

    const url = new URL(request.url);
    const path = url.pathname.replace(/\/+$/, "") || "/";
    const sp = url.searchParams;

    if (path === "/v1/wx" || path === "/v1/alerts") {
      const q = parseLatLon(sp);
      if ("error" in q) return errorResponse(400, q.error);
      if (path === "/v1/alerts") {
        return serveFeed(
          { key: `/v1/alerts?lat=${q.lat}&lon=${q.lon}`, ttlS: ALERTS_TTL_S, build: () => fetchAlerts(q, Math.floor(Date.now() / 1000)), staleFilter: dropEnded },
          ctx,
        );
      }
      const units = sp.get("units") ?? "us";
      if (units !== "us" && units !== "si") return errorResponse(400, "units must be us or si");
      return serveFeed({ key: `/v1/wx?lat=${q.lat}&lon=${q.lon}&units=${units}`, ttlS: WX_TTL_S, build: () => fetchWx(q, units as Units) }, ctx);
    }
    if (path === "/v1/bands") return serveFeed({ key: "/v1/bands", ttlS: BANDS_TTL_S, build: fetchBands }, ctx);
    if (path === "/v1/space") return serveFeed({ key: "/v1/space", ttlS: SPACE_TTL_S, build: fetchSpace }, ctx);

    const fw = /^\/v1\/firmware\/(beta|stable)\.json$/.exec(path);
    if (fw) {
      const channel = fw[1] as Channel;
      return serveFeed(
        { key: `/v1/firmware/${channel}.json`, ttlS: FIRMWARE_TTL_S, build: async () => ({ ...(await fetchManifest(env.FW_REPO, channel)) }), staleFilter: dropNow },
        ctx,
      );
    }

    if (path === "/") return jsonResponse({ name: "shack-relay", endpoints: ENDPOINTS }, 200, 300);
    return errorResponse(404, "not found");
  },
} satisfies ExportedHandler<Env>;
