import { describe, expect, it } from "vitest";
import { gFromKp, mapSpace, rFromFlux, xrayClass } from "../src/feeds/space";
import { fx } from "./helpers";

const inputs = () => ({ kp3h: fx.kp3h(), kp1m: fx.kp1m(), xray: fx.xray(), scales: fx.scales() });

describe("mapSpace (NOAA SWPC)", () => {
  it("maps the 2026-12-08 03:17Z captures", () => {
    expect(mapSpace(inputs())).toEqual({ kp: 0, kpMax24: 3, xray: "C1.0", xrayMax6h: "C1.6", g: 0, r: 0 });
  });

  it("kp falls back to the latest 3-hour bin without the 1-minute product", () => {
    const i = inputs();
    delete (i as any).kp1m;
    expect(mapSpace(i).kp).toBe(1);
  });

  it("kp is the latest 1-minute estimate, rounded to 1 decimal; kpMax24 covers it", () => {
    const i = inputs();
    i.kp1m.push({ time_tag: "2026-12-08T03:18:00", kp_index: 5, estimated_kp: 5.333, kp: "5P" });
    expect(mapSpace(i)).toMatchObject({ kp: 5.3, kpMax24: 5.3 });
  });

  it("kpMax24 only looks at the last 8 three-hour bins", () => {
    const i = inputs();
    i.kp3h[i.kp3h.length - 9].Kp = 8; // 27 h before the latest bin
    expect(mapSpace(i).kpMax24).toBe(3);
    i.kp3h[i.kp3h.length - 8].Kp = 7;
    expect(mapSpace(i).kpMax24).toBe(7);
  });

  it("accepts the older array-of-arrays product format", () => {
    const i = inputs();
    i.kp3h = [["time_tag", "Kp", "a_running", "station_count"], ...i.kp3h.map((r: any) => [r.time_tag, String(r.Kp), r.a_running, r.station_count])];
    delete (i as any).kp1m;
    expect(mapSpace(i)).toMatchObject({ kp: 1, kpMax24: 3 });
  });

  it("G and R come from noaa-scales, else are derived from Kp and X-ray", () => {
    const i = inputs();
    i.scales["0"].G.Scale = "2";
    i.scales["0"].R.Scale = "1";
    expect(mapSpace(i)).toMatchObject({ g: 2, r: 1 });
    delete (i as any).scales;
    i.kp1m.push({ time_tag: "x", estimated_kp: 6.67 });
    i.xray.push({ time_tag: "2026-12-08T03:20:00Z", flux: 2.3e-4, energy: "0.1-0.8nm" });
    expect(mapSpace(i)).toMatchObject({ g: 3, r: 3, xray: "X2.3", xrayMax6h: "X2.3" });
  });

  it("ignores the short X-ray band and bad flux values", () => {
    const i = inputs();
    i.xray.push({ time_tag: "2026-12-08T03:20:00Z", flux: 9e-3, energy: "0.05-0.4nm" });
    i.xray.push({ time_tag: "2026-12-08T03:21:00Z", flux: -1, energy: "0.1-0.8nm" });
    i.xray.push({ time_tag: "2026-12-08T03:22:00Z", flux: null, energy: "0.1-0.8nm" });
    expect(mapSpace(i).xray).toBe("C1.0");
  });

  it.each([
    ["no 3-hour Kp", (i: any) => (i.kp3h = [])],
    ["3-hour Kp not an array", (i: any) => (i.kp3h = { error: true })],
    ["no long-band X-ray", (i: any) => (i.xray = i.xray.filter((r: any) => r.energy !== "0.1-0.8nm"))],
    ["X-ray missing", (i: any) => (i.xray = undefined)],
  ])("throws with %s", (_n, mutate) => {
    const i = inputs();
    mutate(i);
    expect(() => mapSpace(i)).toThrow();
  });

  it("xrayClass truncates within the class", () => {
    expect(xrayClass(1.4376e-6)).toBe("C1.4");
    expect(xrayClass(9.99e-6)).toBe("C9.9");
    expect(xrayClass(1e-5)).toBe("M1.0");
    expect(xrayClass(1.23e-3)).toBe("X12.3");
    expect(xrayClass(4.9e-7)).toBe("B4.9");
    expect(xrayClass(5e-9)).toBe("A0.5");
  });

  it("NOAA scale thresholds", () => {
    expect([4.33, 4.67, 5.67, 6.67, 7.67, 8.67, 9].map(gFromKp)).toEqual([0, 1, 2, 3, 4, 5, 5]);
    expect([9e-6, 1e-5, 5e-5, 1e-4, 1e-3, 2e-3].map(rFromFlux)).toEqual([0, 1, 2, 3, 4, 5]);
  });
});
