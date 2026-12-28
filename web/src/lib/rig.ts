// What the overview and plant pages show, computed from the raw rows. Pure functions only.
import type { PlantId, SampleData, TimerId } from "./columns";
import type { Settings } from "./config";
import { ago } from "./time";

export type EventRow = { boot_id: string; seq: number; ts: string; kind: string; target: string; data: Record<string, unknown> };
export type StatusRow = {
  status: Record<string, unknown>;
  applied: Record<string, unknown>;
  bridge_seen_at: string | null;
  direct_seen_at?: string | null;  // the controller's own calls over Wi-Fi
};

export const CONTROLLER_OFFLINE_S = 90;
export const BRIDGE_OFFLINE_S = 60;
export const SAMPLE_STALE_S = 180;
// The controller calls in over Wi-Fi once a minute, and backs off to 5 minutes on errors.
export const UPLINK_OFFLINE_S = 180;

export type Health = "ok" | "warn" | "down";

export function systemHealth(row: StatusRow | null, lastSampleTs: string | null, now = Date.now()) {
  const bridgeAge = ago(row?.bridge_seen_at, now);
  const ctrlAge = ago(typeof row?.status?.ts === "string" ? row.status.ts : null, now);
  const sampleAge = ago(lastSampleTs, now);
  const uplinkAge = ago(row?.direct_seen_at, now);
  const bridge: Health = bridgeAge === null || bridgeAge > BRIDGE_OFFLINE_S ? "down" : "ok";
  const controller: Health =
    row?.status?.online === false || ctrlAge === null || ctrlAge > CONTROLLER_OFFLINE_S ? "down" : "ok";
  const data: Health = sampleAge === null || sampleAge > SAMPLE_STALE_S ? "down" : "ok";
  const uplink: Health = uplinkAge === null || uplinkAge > UPLINK_OFFLINE_S ? "down" : "ok";
  return { bridge, bridgeAge, uplink, uplinkAge, controller, ctrlAge, data, sampleAge, ntp: row?.status?.ntp_synced !== false };
}

// Alarms the controller keeps through a reboot until someone resets them. Every other alarm
// starts over at boot: if its cause is still there, the controller raises it again.
const LATCHED = new Set(["no_weight_gain", "pump_overrun"]);

// Alarms whose latest event (per target + code) is an "alarm", not an "alarm_clear", ignoring
// non-latched alarms raised before the controller's latest boot.
export function activeAlarms(events: EventRow[]) {
  const sorted = [...events].sort((a, b) => a.ts.localeCompare(b.ts));
  const lastBoot = sorted.filter((e) => e.kind === "boot").at(-1)?.ts ?? "";
  const latest = new Map<string, EventRow>();
  for (const e of sorted) {
    if (e.kind !== "alarm" && e.kind !== "alarm_clear") continue;
    if (e.ts < lastBoot && !LATCHED.has(String(e.data?.code ?? ""))) continue;
    const code = String(e.data?.code ?? "");
    latest.set(`${e.target}|${code}`, e);
  }
  return [...latest.values()]
    .filter((e) => e.kind === "alarm")
    .map((e) => ({ target: e.target, code: String(e.data?.code ?? ""), message: String(e.data?.message ?? ""), ts: e.ts }))
    .sort((a, b) => b.ts.localeCompare(a.ts));
}

export function wateringsFor(events: EventRow[], target: string) {
  return events
    .filter((e) => e.kind === "watering_end" && e.target === target)
    .sort((a, b) => b.ts.localeCompare(a.ts));
}

// Water delivered since `since`: grams (= ml) from the scale for weighed plants, the
// calibrated estimate for timer groups.
export function deliveredSince(events: EventRow[], target: string, since: Date): number {
  return wateringsFor(events, target)
    .filter((e) => new Date(e.ts) >= since)
    .reduce((sum, e) => {
      const v = Number(e.data?.delivered_g ?? e.data?.delivered_ml_est ?? 0);
      return sum + (Number.isFinite(v) && v > 0 ? v : 0);
    }, 0);
}

export type PlantState = "ok" | "alarm" | "off" | "setup" | "nodata" | "timer";

export function plantState(id: PlantId, settings: Settings | null, latest: SampleData | null, alarms: { target: string }[]): PlantState {
  const p = settings?.plants?.[id];
  if (!p) return "off";
  if (alarms.some((a) => a.target === id)) return "alarm";
  if (!p.enabled) return "off";
  if (p.target_g === null && (p.timer_s ?? 0) > 0) return "timer";
  if (p.target_g === null || p.pump_ml_per_s === null) return "setup";
  if (!latest || typeof latest[`${id}_weight_g`] !== "number") return "nodata";
  return "ok";
}

export function timerIds(settings: Settings | null): TimerId[] {
  return Object.keys(settings?.timers ?? {}) as TimerId[];
}

// Vapour pressure deficit, kPa (Tetens). Same formula as the bridge.
export function vpdKpa(tC: number, rhPct: number): number {
  const es = 0.6108 * Math.exp((17.27 * tC) / (tC + 237.3));
  return Math.round(es * (1 - rhPct / 100) * 1000) / 1000;
}

// Daily water use (transpiration estimate): start weight + water given - end weight, per lab day.
export function dailyUse(
  days: { day: string; first: number | null; last: number | null; delivered: number }[],
): { day: string; use_g: number | null }[] {
  return days.map((d) => ({
    day: d.day,
    use_g: d.first === null || d.last === null ? null : Math.round(d.first + d.delivered - d.last),
  }));
}
