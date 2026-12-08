/**
 * Board-format fixtures (test/fixtures/board/*.json): exactly what the board receives, built from the raw
 * captures. The firmware simulator's offline mode (--fixtures relay/test/fixtures/board/) reads these, so
 * this test keeps them in step with the mapping. After a mapping change, the failure message of each test is
 * the new body (one line, BOARD_JSON <name> <json>): write it to the file, pretty-printed.
 */
import { describe, expect, it } from "vitest";
import { envelope, MIN_POLL_S } from "../src/cache";
import { WX_TTL_S, mapWx } from "../src/feeds/wx";
import { ALERTS_TTL_S, mapAlerts } from "../src/feeds/alerts";
import { BANDS_TTL_S, mapBands } from "../src/feeds/bands";
import { SPACE_TTL_S, mapSpace } from "../src/feeds/space";
import { FIXTURE_NOW_MS, fx } from "./helpers";

const board = import.meta.glob("./fixtures/board/*.json", { eager: true, import: "default" }) as Record<string, unknown>;
const TS = Math.floor(FIXTURE_NOW_MS / 1000);
const env = (body: Record<string, unknown>, ttl: number) => envelope(body, TS, Math.max(MIN_POLL_S, ttl), false);

const built: Record<string, unknown> = {
  wx: env(mapWx(fx.omUs()), WX_TTL_S),
  alerts_none: env(mapAlerts(fx.nwsNone(), TS), ALERTS_TTL_S),
  alerts_active: env(mapAlerts({ features: [...fx.nwsWind().features, ...fx.nwsFlood().features] }, TS), ALERTS_TTL_S),
  bands: env(mapBands(fx.hamqsl()), BANDS_TTL_S),
  space: env(mapSpace({ kp3h: fx.kp3h(), kp1m: fx.kp1m(), xray: fx.xray(), scales: fx.scales() }), SPACE_TTL_S),
};

describe("board fixtures", () => {
  it.each(Object.keys(built))("%s.json matches the mapping of the raw captures and is <= 1 KB", (name) => {
    const file = board[`./fixtures/board/${name}.json`];
    expect(file, `BOARD_JSON ${name} ${JSON.stringify(built[name])}`).toEqual(built[name]);
    expect(JSON.stringify(file).length).toBeLessThanOrEqual(1024);
  });
});
