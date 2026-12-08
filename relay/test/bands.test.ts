import { describe, expect, it } from "vitest";
import { mapBands, parseUpdated } from "../src/feeds/bands";
import { fx } from "./helpers";

describe("mapBands (HamQSL solar XML)", () => {
  it("maps SFI, A, K, updated and the 8 band ratings", () => {
    expect(mapBands(fx.hamqsl())).toEqual({
      sfi: 125,
      a: 9,
      k: 1,
      updated: Date.UTC(2026, 11, 8, 3, 17) / 1000,
      bands: {
        "80-40": { d: "F", n: "G" },
        "30-20": { d: "G", n: "G" },
        "17-15": { d: "G", n: "G" },
        "12-10": { d: "F", n: "P" },
      },
    });
  });

  it("unexpected rating text maps to P", () => {
    const xml = fx.hamqsl().replace('time="night">Poor<', 'time="night">Band Closed<');
    expect(mapBands(xml).bands["12-10"].n).toBe("P");
  });

  it("unparsable updated -> 0, still valid", () => {
    const xml = fx.hamqsl().replace(/<updated>[^<]*<\/updated>/, "<updated>soon</updated>");
    expect(mapBands(xml).updated).toBe(0);
  });

  it.each([
    ["an HTML block page", "<html><body>Access denied</body></html>"],
    ["empty", ""],
    ["truncated XML", () => fx.hamqsl().slice(0, 600)],
    ["a missing band", () => fx.hamqsl().replace(/<band name="17m-15m" time="night">[^<]*<\/band>/, "")],
    ["no solar flux", () => fx.hamqsl().replace(/<solarflux>[^<]*<\/solarflux>/, "<solarflux></solarflux>")],
    ["non-numeric K", () => fx.hamqsl().replace(/<kindex>[^<]*<\/kindex>/, "<kindex>No Report</kindex>")],
  ])("throws on %s", (_n, x) => {
    expect(() => mapBands(typeof x === "function" ? x() : x)).toThrow();
  });

  it("parseUpdated", () => {
    expect(parseUpdated(" 08 Dec 2026 0315 GMT")).toBe(Date.UTC(2026, 11, 8, 3, 15) / 1000);
    expect(parseUpdated("1 jan 2027 2359 GMT")).toBe(Date.UTC(2027, 0, 1, 23, 59) / 1000);
    expect(parseUpdated(null)).toBe(0);
    expect(parseUpdated("08 Foo 2026 0315 GMT")).toBe(0);
  });
});
