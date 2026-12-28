import { describe, expect, it } from "vitest";
import { COLUMNS, csvHeader, csvRow } from "./columns";
import { diffSettings, parseTimes, settingsFromForm, type Settings } from "./config";
import { activeAlarms, dailyUse, deliveredSince, plantState, systemHealth, vpdKpa, type EventRow } from "./rig";
import { labDay, labMidnight } from "./time";
import { safeNext } from "./safe-next";

const base: Settings = {
  plants: {
    p1: { enabled: true, treatment: "control", target_g: 2150, trigger_deficit_g: 40, tolerance_g: 5, max_dose_ml: 150,
      max_daily_ml: 800, pump_ml_per_s: 1.8, schedule: ["06:00"], on_deficit: true, scale: { zero_raw: 512000, g_per_count: 0.0073 } },
  },
  timers: { em: { enabled: true, times: ["07:00"], duration_s: 60 } },
  safety: { settle_s: 60, max_pulse_s: 30, stale_after_s: 180, jug_low_g: 2000 },
};
const form = (o: Record<string, string>) => {
  const f = new FormData();
  for (const [k, v] of Object.entries(o)) f.set(k, v);
  return f;
};
const ev = (ts: string, kind: string, target: string, data: Record<string, unknown> = {}): EventRow =>
  ({ boot_id: "a", seq: 0, ts, kind, target, data });

describe("columns", () => {
  it("matches the contract layout", () => {
    expect(COLUMNS[0]).toBe("ts_utc");
    expect(COLUMNS).toContain("p5_soil_ec_us_cm");
    expect(COLUMNS.at(-1)).toBe("lockouts");
    expect(new Set(COLUMNS).size).toBe(COLUMNS.length);
  });
  it("writes empty cells for missing values and neutralises formulas", () => {
    const row = csvRow("2026-11-29T14:00:00Z", { p1_weight_g: 2140.3, p1_stable: true, lockouts: "=HYPERLINK(1)" });
    const cells = row.split(",");
    expect(cells[0]).toBe("2026-11-29T14:00:00Z");
    expect(cells[COLUMNS.indexOf("p1_weight_g")]).toBe("2140.3");
    expect(cells[COLUMNS.indexOf("p1_stable")]).toBe("true");
    expect(cells[COLUMNS.indexOf("p2_weight_g")]).toBe("");
    expect(row.endsWith("'=HYPERLINK(1)")).toBe(true);
    expect(csvHeader().split(",").length).toBe(cells.length);
  });
});

describe("settings form", () => {
  it("parses times", () => {
    expect(parseTimes("14:00, 6:00 6:00")).toEqual(["06:00", "14:00"]);
    expect(parseTimes("")).toEqual([]);
    expect(parseTimes("25:00")).toBeNull();
  });
  it("applies values, keeps calibration it didn't show, and reads unticked boxes", () => {
    const { settings, errors } = settingsFromForm(
      form({ "p1.present": "1", "p1.target_g": "2200", "p1.pump_ml_per_s": "1,9", "p1.schedule": "6:00,15:00", "em.present": "1" }),
      base,
    );
    expect(errors).toEqual([]);
    expect(settings.plants.p1?.target_g).toBe(2200);
    expect(settings.plants.p1?.pump_ml_per_s).toBe(1.9);
    expect(settings.plants.p1?.enabled).toBe(false);
    expect(settings.plants.p1?.scale).toEqual(base.plants.p1?.scale);
    expect(settings.timers.em?.enabled).toBe(false);
    expect(base.plants.p1?.target_g).toBe(2150);
  });
  it("reports out-of-range values and allows clearing optional ones", () => {
    const { settings, errors } = settingsFromForm(form({ "p1.max_dose_ml": "500", "p1.target_g": "" }), base);
    expect(errors.map((e) => e.field)).toEqual(["p1.max_dose_ml"]);
    expect(settings.plants.p1?.target_g).toBeNull();
  });
  it("diffs settings into readable paths", () => {
    const next = structuredClone(base);
    next.plants.p1!.target_g = 2200;
    next.timers.em!.times = ["07:00", "15:00"];
    expect(diffSettings(base, next).map((d) => d.path)).toEqual(["plants.p1.target_g", "timers.em.times"]);
  });
});

describe("rig", () => {
  const now = Date.parse("2026-11-29T14:00:00Z");
  it("health: everything fresh is ok, a quiet bridge is down", () => {
    const row = { status: { online: true, ts: "2026-11-29T13:59:40Z" }, applied: {}, bridge_seen_at: "2026-11-29T13:59:55Z" };
    expect(systemHealth(row, "2026-11-29T13:59:00Z", now)).toMatchObject({ bridge: "ok", controller: "ok", data: "ok" });
    expect(systemHealth({ ...row, bridge_seen_at: "2026-11-29T13:50:00Z" }, null, now)).toMatchObject({ bridge: "down", data: "down" });
    // The Wi-Fi uplink is its own line: down when it never called, ok within 3 minutes.
    expect(systemHealth(row, null, now)).toMatchObject({ uplink: "down" });
    expect(systemHealth({ ...row, direct_seen_at: "2026-11-29T13:58:00Z" }, null, now)).toMatchObject({ uplink: "ok" });
  });
  it("alarms clear only when the matching alarm_clear is later", () => {
    const events = [
      ev("2026-11-29T10:00:00Z", "alarm", "p1", { code: "no_weight_gain" }),
      ev("2026-11-29T11:00:00Z", "alarm", "p2", { code: "stale_data" }),
      ev("2026-11-29T12:00:00Z", "alarm_clear", "p2", { code: "stale_data" }),
    ];
    expect(activeAlarms(events).map((a) => a.target)).toEqual(["p1"]);
    // After a reboot: the stale jug alarm is gone, the latched one stays.
    const rebooted = [
      ev("2026-11-29T10:00:00Z", "alarm", "system", { code: "jug_low" }),
      ev("2026-11-29T10:01:00Z", "alarm", "p2", { code: "no_weight_gain" }),
      ev("2026-11-29T11:00:00Z", "boot", ""),
    ];
    expect(activeAlarms(rebooted).map((a) => a.code)).toEqual(["no_weight_gain"]);
  });
  it("sums water since a time, weights for plants and estimates for timers", () => {
    const events = [
      ev("2026-11-29T09:00:00Z", "watering_end", "p1", { delivered_g: 100 }),
      ev("2026-11-28T09:00:00Z", "watering_end", "p1", { delivered_g: 999 }),
      ev("2026-11-29T09:00:00Z", "watering_end", "em", { delivered_ml_est: 120 }),
    ];
    const since = new Date("2026-11-29T03:00:00Z");
    expect(deliveredSince(events, "p1", since)).toBe(100);
    expect(deliveredSince(events, "em", since)).toBe(120);
  });
  it("plant state", () => {
    expect(plantState("p1", base, { p1_weight_g: 1 }, [])).toBe("ok");
    expect(plantState("p1", base, { p1_weight_g: 1 }, [{ target: "p1" }])).toBe("alarm");
    expect(plantState("p2", base, null, [])).toBe("off");
    const setup = structuredClone(base);
    setup.plants.p1!.pump_ml_per_s = null;
    expect(plantState("p1", setup, null, [])).toBe("setup");
    const timed = structuredClone(base);
    timed.plants.p1!.target_g = null;
    timed.plants.p1!.timer_s = 60;
    expect(plantState("p1", timed, null, [])).toBe("timer");
  });
  it("vpd and daily use", () => {
    expect(vpdKpa(25, 50)).toBeCloseTo(1.584, 2);
    expect(dailyUse([{ day: "2026-11-29", first: 2100, last: 2050, delivered: 150 }])).toEqual([{ day: "2026-11-29", use_g: 200 }]);
  });
});

describe("time and redirects", () => {
  it("lab midnight is local, in UTC (Chile summer time is UTC-3)", () => {
    expect(labMidnight("2026-11-29").toISOString()).toBe("2026-11-29T03:00:00.000Z");
    expect(labMidnight("2026-07-01").toISOString()).toBe("2026-07-01T04:00:00.000Z");
    expect(labDay(new Date("2026-11-29T02:00:00Z"))).toBe("2026-11-28");
  });
  it("safeNext", () => {
    expect(safeNext("/plants/p1")).toBe("/plants/p1");
    for (const bad of ["@evil.com", "//evil.com", "/\\evil.com", "https://evil.com"]) expect(safeNext(bad)).toBe("/");
  });
});

import { exportRange } from "./export";
describe("export range", () => {
  it("covers whole lab days and caps the length", () => {
    const r = exportRange("2026-11-01", "2026-11-02")!;
    expect(r.from.toISOString()).toBe("2026-11-01T03:00:00.000Z");
    expect(r.to.toISOString()).toBe("2026-11-03T03:00:00.000Z");
    expect(exportRange("2026-01-01", "2026-11-01")).toBeNull();
    expect(exportRange("2026-11-02", "2026-11-01")).toBeNull();
    expect(exportRange("x", "2026-11-01")).toBeNull();
  });
});

import { readFileSync } from "node:fs";
describe("shared column list", () => {
  it("matches config/columns.json, which the lab PC bridge reads", () => {
    const shared = JSON.parse(readFileSync(new URL("../../../config/columns.json", import.meta.url), "utf8"));
    expect(shared.columns).toEqual(COLUMNS);
  });
});
