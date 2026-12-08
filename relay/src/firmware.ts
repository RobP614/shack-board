/** /v1/firmware/:channel.json: validated proxy of the OTA manifest CI writes to the GitHub release tagged "channels". */
import { UpstreamError, fetchOk } from "./http";

export const FIRMWARE_TTL_S = 60; // short: an "update now" flip reaches boards within a couple of minutes
export type Channel = "beta" | "stable";

export interface FirmwareManifest {
  version: string;
  url: string;
  sha256: string;
  /** Owner's "update now" switch: present only when exactly true. */
  now?: true;
}

const SEMVER_RE = /^(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)(-[0-9A-Za-z-]+(\.[0-9A-Za-z-]+)*)?(\+[0-9A-Za-z.-]+)?$/;
const SHA256_RE = /^[0-9a-fA-F]{64}$/;

export const manifestUrl = (repo: string, channel: Channel) => `https://github.com/${repo}/releases/download/channels/${channel}.json`;

/** Shape the board relies on: semver version, https github.com url, 64-hex sha256. Every other field is dropped. */
export function validManifest(x: unknown): FirmwareManifest | null {
  if (!x || typeof x !== "object") return null;
  const { version, url, sha256, now } = x as Record<string, unknown>;
  if (typeof version !== "string" || version.length > 64 || !SEMVER_RE.test(version)) return null;
  if (typeof sha256 !== "string" || !SHA256_RE.test(sha256)) return null;
  if (typeof url !== "string" || url.length > 299) return null;
  let u: URL;
  try {
    u = new URL(url);
  } catch {
    return null;
  }
  if (u.protocol !== "https:" || u.hostname !== "github.com") return null;
  return { version, url, sha256: sha256.toLowerCase(), ...(now === true ? { now: true as const } : {}) };
}

export async function fetchManifest(repo: string, channel: Channel): Promise<FirmwareManifest> {
  // fetch follows the release-asset redirect to the CDN host by default.
  const text = await fetchOk(manifestUrl(repo, channel), "application/json");
  let raw: unknown;
  try {
    raw = JSON.parse(text);
  } catch {
    throw new UpstreamError("github: bad JSON");
  }
  const m = validManifest(raw);
  if (!m) throw new UpstreamError("github: invalid manifest");
  return m;
}

/** A stale manifest never carries the update-now switch (it may have been switched off since). */
export function dropNow(body: Record<string, unknown>): Record<string, unknown> {
  const { now: _now, ...rest } = body;
  return rest;
}
