/**
 * Per-query cache with a last-good copy (pattern from the Bills relay, generalised to many keys).
 *
 * Layers: an in-isolate Map in front of the Cache API (per colo). Each query key has
 *  - a fresh copy, valid for the feed's TTL (expiry carried in an x-relay-expires header), and
 *  - a last-good copy (7 days) served with stale:true when the upstream fails.
 * After an upstream failure the stale body is held as the fresh copy for STALE_HOLD_S so a flapping
 * upstream is not hit by every request. `poll` = seconds until the fresh copy expires, at least MIN_POLL_S.
 *
 * Kept out of index.ts: the Workers runtime treats every named export of the entry module as an entrypoint.
 */
import { UpstreamError, jsonResponse, errorResponse } from "./http";

export const MIN_POLL_S = 60;
export const STALE_HOLD_S = 60;
export const LAST_GOOD_TTL_S = 7 * 24 * 3600;
/** Bound on in-isolate entries per map (oldest dropped first). */
export const MEM_MAX_KEYS = 500;

/** A feed body as built from upstream (no v/ts/poll/stale; the envelope adds them). */
export type Body = Record<string, unknown>;

export interface Envelope extends Body {
  v: 1;
  ts: number;
  poll: number;
  stale: boolean;
}

interface Entry {
  /** JSON of the envelope without `poll` (poll depends on when it is served). */
  body: string;
  expiresMs: number;
}

export const mem = {
  fresh: new Map<string, Entry>(),
  lastGood: new Map<string, string>(),
  inflight: new Map<string, Promise<Response>>(),
};

/** Test hook: reset the in-memory layer. */
export function _resetMemory(): void {
  mem.fresh.clear();
  mem.lastGood.clear();
  mem.inflight.clear();
}
/** Test hook: expire every in-memory fresh copy (as if the TTL passed). */
export function _expireMemoryFresh(): void {
  mem.fresh.clear();
}

function memSet<V>(m: Map<string, V>, key: string, value: V): void {
  m.delete(key);
  m.set(key, value);
  while (m.size > MEM_MAX_KEYS) m.delete(m.keys().next().value as string);
}

export const freshKey = (key: string) => `https://relay.internal/fresh${key}`;
export const lastGoodKey = (key: string) => `https://relay.internal/last-good${key}`;

/** The contract envelope, fields in a stable order. Exported for the board fixtures test. */
export function envelope(body: Body, tsS: number, poll: number, stale: boolean): Envelope {
  const { v: _v, ts: _t, poll: _p, stale: _s, ...rest } = body;
  return { v: 1, ts: tsS, poll, stale, ...rest };
}

function pollFor(expiresMs: number, nowMs: number): number {
  return Math.max(MIN_POLL_S, Math.ceil((expiresMs - nowMs) / 1000));
}

/** Stored (poll-less) JSON -> response with poll for now. */
function serve(entry: Entry, nowMs: number, source: string): Response {
  const stored = JSON.parse(entry.body) as Envelope;
  const poll = pollFor(entry.expiresMs, nowMs);
  return jsonResponse(envelope(stored, stored.ts, poll, stored.stale), 200, poll, source);
}

function cacheable(body: string, ttlS: number, expiresMs: number): Response {
  return new Response(body, {
    headers: { "content-type": "application/json", "cache-control": `max-age=${ttlS}`, "x-relay-expires": String(expiresMs) },
  });
}

async function cacheGetFresh(key: string, nowMs: number): Promise<Entry | null> {
  try {
    const hit = await caches.default.match(freshKey(key));
    if (!hit) return null;
    const expiresMs = Number(hit.headers.get("x-relay-expires"));
    if (!Number.isFinite(expiresMs) || expiresMs <= nowMs) return null;
    return { body: await hit.text(), expiresMs };
  } catch {
    return null;
  }
}

async function lastGood(key: string): Promise<Envelope | null> {
  const m = mem.lastGood.get(key);
  if (m) return JSON.parse(m) as Envelope;
  try {
    const hit = await caches.default.match(lastGoodKey(key));
    if (!hit) return null;
    const last = (await hit.json()) as Envelope;
    return last && typeof last === "object" && last.v === 1 ? last : null;
  } catch {
    return null;
  }
}

export interface FeedSpec {
  /** Cache key: route plus normalised query, e.g. "/v1/wx?lat=40.71&lon=-74.01&units=us". */
  key: string;
  ttlS: number;
  /** Fetch upstream and map; throw on any failure (UpstreamError preferred). */
  build: () => Promise<Body>;
  /** Applied to a last-good body before it is served stale (e.g. drop expired alerts). */
  staleFilter?: (body: Body, nowMs: number) => Body;
}

/** Fresh copy, else build (one build per key per isolate at a time), else last good (stale), else 503. */
export async function serveFeed(spec: FeedSpec, ctx: ExecutionContext): Promise<Response> {
  const nowMs = Date.now();
  const m = mem.fresh.get(spec.key);
  if (m && m.expiresMs > nowMs) return serve(m, nowMs, "memory");

  const c = await cacheGetFresh(spec.key, nowMs);
  if (c) {
    memSet(mem.fresh, spec.key, c);
    return serve(c, nowMs, "cache");
  }

  const running = mem.inflight.get(spec.key);
  if (running) return (await running).clone();
  const p = rebuild(spec, ctx, nowMs).finally(() => mem.inflight.delete(spec.key));
  mem.inflight.set(spec.key, p);
  return (await p).clone();
}

async function rebuild(spec: FeedSpec, ctx: ExecutionContext, nowMs: number): Promise<Response> {
  const tsS = Math.floor(nowMs / 1000);
  try {
    const built = await spec.build();
    const expiresMs = nowMs + spec.ttlS * 1000;
    const body = JSON.stringify(envelope(built, tsS, 0, false));
    const entry = { body, expiresMs };
    memSet(mem.fresh, spec.key, entry);
    memSet(mem.lastGood, spec.key, body);
    ctx.waitUntil(
      Promise.all([
        caches.default.put(freshKey(spec.key), cacheable(body, spec.ttlS, expiresMs)),
        caches.default.put(lastGoodKey(spec.key), cacheable(body, LAST_GOOD_TTL_S, 0)),
      ]).catch(() => undefined),
    );
    return serve(entry, nowMs, "miss");
  } catch (err) {
    const msg = err instanceof UpstreamError ? err.message : "upstream failed";
    console.warn(`${spec.key}: ${err instanceof Error ? err.message : String(err)}`);
    const last = await lastGood(spec.key);
    if (!last) return errorResponse(503, msg);
    const filtered = spec.staleFilter ? spec.staleFilter(last, nowMs) : last;
    const expiresMs = nowMs + STALE_HOLD_S * 1000;
    const entry = { body: JSON.stringify(envelope(filtered, last.ts, 0, true)), expiresMs };
    memSet(mem.fresh, spec.key, entry);
    ctx.waitUntil(caches.default.put(freshKey(spec.key), cacheable(entry.body, STALE_HOLD_S, expiresMs)).catch(() => undefined));
    return serve(entry, nowMs, "stale");
  }
}
