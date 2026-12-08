/** Upstream fetch helpers and JSON response helpers shared by every endpoint. */

/** Contact string for upstreams that ask for one (NWS requires a User-Agent). Sent to every upstream. */
export const USER_AGENT = "shack-board (https://github.com/RobP614/shack-board)";
/** Per upstream request, body read included. Well under the board's 75 s guard. */
export const UPSTREAM_TIMEOUT_MS = 8000;

export const CORS = { "access-control-allow-origin": "*" } as const;

/** Thrown for any upstream problem (network, timeout, non-2xx, malformed body). Message is short and safe to return. */
export class UpstreamError extends Error {}

export interface Fetched {
  status: number;
  text: string;
}

/** GET with a timeout covering the body read. Resolves for any HTTP status; rejects (UpstreamError) on network error or timeout. */
export async function fetchText(url: string, accept: string): Promise<Fetched> {
  const ctrl = new AbortController();
  const timer = setTimeout(() => ctrl.abort(), UPSTREAM_TIMEOUT_MS);
  try {
    const res = await fetch(url, { signal: ctrl.signal, headers: { accept, "user-agent": USER_AGENT } });
    return { status: res.status, text: await res.text() };
  } catch (err) {
    const host = new URL(url).hostname;
    if (ctrl.signal.aborted) throw new UpstreamError(`${host}: timeout`);
    throw new UpstreamError(`${host}: ${err instanceof Error ? err.message : "fetch failed"}`);
  } finally {
    clearTimeout(timer);
  }
}

/** fetchText, then require 2xx. */
export async function fetchOk(url: string, accept: string): Promise<string> {
  const r = await fetchText(url, accept);
  if (r.status < 200 || r.status > 299) throw new UpstreamError(`${new URL(url).hostname}: HTTP ${r.status}`);
  return r.text;
}

/** fetchOk, then parse JSON. */
export async function fetchJson(url: string, accept = "application/json"): Promise<unknown> {
  const text = await fetchOk(url, accept);
  try {
    return JSON.parse(text);
  } catch {
    throw new UpstreamError(`${new URL(url).hostname}: bad JSON`);
  }
}

export function jsonResponse(data: unknown, status = 200, maxAgeS = 0, source?: string): Response {
  const headers: Record<string, string> = {
    "content-type": "application/json",
    "cache-control": maxAgeS > 0 ? `max-age=${maxAgeS}` : "no-store",
    ...CORS,
  };
  if (source) headers["x-relay-cache"] = source; // memory | cache | miss | stale | error
  return new Response(typeof data === "string" ? data : JSON.stringify(data), { status, headers });
}

/** Error body in the contract envelope (400 / 404 / 405 / 503). */
export function errorResponse(status: number, error: string): Response {
  return jsonResponse({ v: 1, ts: Math.floor(Date.now() / 1000), poll: 60, stale: true, error }, status);
}

/** Small helpers for the pure mappers. */
export function isObj(x: unknown): x is Record<string, unknown> {
  return typeof x === "object" && x !== null && !Array.isArray(x);
}

/** A finite number (numeric strings accepted), else null. */
export function numOrNull(x: unknown): number | null {
  if (typeof x === "number") return Number.isFinite(x) ? x : null;
  if (typeof x === "string" && x.trim() !== "") {
    const n = Number(x);
    return Number.isFinite(n) ? n : null;
  }
  return null;
}

/** A finite number, else UpstreamError naming the field. */
export function reqNum(x: unknown, what: string): number {
  const n = numOrNull(x);
  if (n === null) throw new UpstreamError(`missing ${what}`);
  return n;
}

/** ISO 8601 -> epoch seconds, or 0 when absent/unparsable. */
export function isoToEpoch(x: unknown): number {
  if (typeof x !== "string") return 0;
  const ms = Date.parse(x);
  return Number.isFinite(ms) ? Math.floor(ms / 1000) : 0;
}
