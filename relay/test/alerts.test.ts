import { describe, expect, it } from "vitest";
import { alertsUrl, dropEnded, mapAlerts } from "../src/feeds/alerts";
import { FIXTURE_NOW_MS, fx } from "./helpers";

const NOW_S = Math.floor(FIXTURE_NOW_MS / 1000);
const feature = (p: Record<string, unknown>) => ({
  properties: { status: "Actual", messageType: "Alert", severity: "Moderate", urgency: "Expected", onset: "2026-12-08T01:00:00Z", ends: null, expires: "2026-12-09T00:00:00Z", ...p },
});

describe("mapAlerts (NWS)", () => {
  it("no active alerts -> []", () => {
    expect(mapAlerts(fx.nwsNone(), NOW_S)).toEqual({ alerts: [] });
  });

  it("flood warning with no end time -> ends 0", () => {
    expect(mapAlerts(fx.nwsFlood(), NOW_S)).toEqual({
      alerts: [{ event: "FLOOD WARNING", sev: "Severe", urg: "Immediate", onset: Date.parse("2026-12-07T20:18:00-05:00") / 1000, ends: 0 }],
    });
  });

  it("future high wind watch keeps onset and ends", () => {
    expect(mapAlerts(fx.nwsWind(), NOW_S).alerts).toEqual([
      { event: "HIGH WIND WATCH", sev: "Severe", urg: "Future", onset: Date.parse("2026-12-08T12:00:00-07:00") / 1000, ends: Date.parse("2026-12-09T12:00:00-07:00") / 1000 },
    ]);
  });

  it("sorts by severity, then urgency, then onset; max 3; one per event name", () => {
    const raw = {
      features: [
        feature({ event: "Wind Advisory", severity: "Moderate" }),
        feature({ event: "Flood Warning", severity: "Severe", urgency: "Expected" }),
        feature({ event: "Flood Warning", severity: "Severe", urgency: "Immediate" }),
        feature({ event: "Tornado Warning", severity: "Extreme", urgency: "Immediate" }),
        feature({ event: "Special Weather Statement", severity: "Minor" }),
        feature({ event: "Winter Storm Watch", severity: "Severe", urgency: "Future" }),
      ],
    };
    const a = mapAlerts(raw, NOW_S).alerts;
    expect(a.map((x) => x.event)).toEqual(["TORNADO WARNING", "FLOOD WARNING", "WINTER STORM WATCH"]);
    expect(a[1].urg).toBe("Immediate");
  });

  it("drops ended, expired, cancelled, non-Actual and nameless alerts", () => {
    const raw = {
      features: [
        feature({ event: "Ended", ends: "2026-12-08T03:00:00Z" }),
        feature({ event: "Expired", expires: "2026-12-08T03:00:00Z" }),
        feature({ event: "Cancelled", messageType: "Cancel" }),
        feature({ event: "Test", status: "Test" }),
        feature({ event: "" }),
        { nope: true },
        null,
        feature({ event: "Kept" }),
      ],
    };
    expect(mapAlerts(raw, NOW_S).alerts.map((x) => x.event)).toEqual(["KEPT"]);
  });

  it("unknown severity -> Minor; unknown urgency -> Unknown; onset falls back to effective; long names cut to 40", () => {
    const a = mapAlerts(
      { features: [feature({ event: "x".repeat(60), severity: "Unknown", urgency: "Soon", onset: null, effective: "2026-12-08T02:00:00Z" })] },
      NOW_S,
    ).alerts[0];
    expect(a).toEqual({ event: "X".repeat(40), sev: "Minor", urg: "Unknown", onset: Date.parse("2026-12-08T02:00:00Z") / 1000, ends: 0 });
  });

  it.each([[null], ["str"], [{}], [{ features: "x" }]])("throws on malformed body %j", (raw) => {
    expect(() => mapAlerts(raw, NOW_S)).toThrow();
  });

  it("dropEnded (stale path) removes alerts that ended since caching, keeps open-ended ones", () => {
    const body = { alerts: [{ event: "A", ends: 100 }, { event: "B", ends: 0 }, { event: "C", ends: 300 }] };
    expect(dropEnded(body, 200_000)).toEqual({ alerts: [{ event: "B", ends: 0 }, { event: "C", ends: 300 }] });
  });

  it("upstream URL: point with rounded coords, actual alerts and updates only", () => {
    expect(alertsUrl({ lat: "40.71", lon: "-74.01" })).toBe(
      "https://api.weather.gov/alerts/active?point=40.71,-74.01&status=actual&message_type=alert,update",
    );
  });
});
