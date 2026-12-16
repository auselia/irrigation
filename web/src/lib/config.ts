// The settings document (docs/CONTRACT.md 1.4): types, the hard limits, form parsing and a
// readable "what changed" diff. The limits mirror the database (config_errors) and the
// firmware; this copy only exists so people see the problem on the form.
import type { PlantId, TimerId } from "./columns";

export type PlantSettings = {
  enabled: boolean;
  treatment: "control" | "drought";
  target_g: number | null;
  trigger_deficit_g: number;
  tolerance_g: number;
  max_dose_ml: number;
  max_daily_ml: number;
  pump_ml_per_s: number | null;
  schedule: string[];
  on_deficit: boolean;
  timer_s?: number | null;  // fixed-time watering while target_g is not set
  scale?: { zero_raw: number; g_per_count: number };
};
export type TimerSettings = { enabled: boolean; times: string[]; duration_s: number; pump_ml_per_s?: number | null };
export type Settings = {
  plants: Partial<Record<PlantId, PlantSettings>>;
  timers: Partial<Record<TimerId, TimerSettings>>;
  safety: { settle_s: number; max_pulse_s: number; stale_after_s: number; jug_low_g: number };
};

type Range = [number, number];
export const LIMITS = {
  target_g: [100, 30000] as Range,
  trigger_deficit_g: [1, 2000] as Range,
  tolerance_g: [1, 200] as Range,
  max_dose_ml: [1, 300] as Range,
  max_daily_ml: [0, 2000] as Range,
  pump_ml_per_s: [0.01, 50] as Range,
  duration_s: [0, 600] as Range,
  timer_s: [0, 600] as Range,
  settle_s: [10, 600] as Range,
  max_pulse_s: [1, 60] as Range,
  stale_after_s: [60, 3600] as Range,
  jug_low_g: [0, 30000] as Range,
};

const TIME_RE = /^([01][0-9]|2[0-3]):[0-5][0-9]$/;

// "6:00, 14:00" -> ["06:00", "14:00"]; returns null if any entry is not a time.
export function parseTimes(raw: string): string[] | null {
  const items = raw.split(/[,\s;]+/).map((s) => s.trim()).filter(Boolean);
  const out: string[] = [];
  for (const it of items) {
    const m = it.match(/^(\d{1,2}):(\d{2})$/);
    const t = m ? `${m[1].padStart(2, "0")}:${m[2]}` : "";
    if (!TIME_RE.test(t)) return null;
    out.push(t);
  }
  return [...new Set(out)].sort();
}

export type FieldError = { field: string; key: string; range?: Range };

// Reads the settings form. Field names are "<scope>.<field>", e.g. "p1.target_g",
// "em.times", "safety.settle_s". Unknown fields are ignored; previous values fill anything
// the form doesn't carry (like calibration), so a save never drops data it didn't show.
export function settingsFromForm(form: FormData, previous: Settings): { settings: Settings; errors: FieldError[] } {
  const errors: FieldError[] = [];
  const s: Settings = structuredClone(previous);
  const get = (k: string) => (form.has(k) ? String(form.get(k) ?? "").trim() : null);

  const num = (k: string, range: Range, optional = false): number | null | undefined => {
    const v = get(k);
    if (v === null) return undefined;
    if (v === "") {
      if (optional) return null;
      errors.push({ field: k, key: "required" });
      return undefined;
    }
    const n = Number(v.replace(",", "."));
    if (!Number.isFinite(n) || n < range[0] || n > range[1]) {
      errors.push({ field: k, key: "range", range });
      return undefined;
    }
    return n;
  };
  const times = (k: string): string[] | undefined => {
    const v = get(k);
    if (v === null) return undefined;
    const t = parseTimes(v);
    if (t === null) errors.push({ field: k, key: "times" });
    return t ?? undefined;
  };
  const set = <T extends object>(obj: T, key: keyof T, v: unknown) => {
    if (v !== undefined) (obj as Record<string, unknown>)[key as string] = v;
  };

  for (const [id, p] of Object.entries(s.plants) as [PlantId, PlantSettings][]) {
    // Checkboxes send nothing when unticked, so a hidden "<id>.present" marks the section as shown.
    if (form.has(`${id}.present`)) {
      p.enabled = form.get(`${id}.enabled`) === "on";
      p.on_deficit = form.get(`${id}.on_deficit`) === "on";
    }
    const tr = get(`${id}.treatment`);
    if (tr === "control" || tr === "drought") p.treatment = tr;
    set(p, "target_g", num(`${id}.target_g`, LIMITS.target_g, true));
    set(p, "trigger_deficit_g", num(`${id}.trigger_deficit_g`, LIMITS.trigger_deficit_g));
    set(p, "tolerance_g", num(`${id}.tolerance_g`, LIMITS.tolerance_g));
    set(p, "max_dose_ml", num(`${id}.max_dose_ml`, LIMITS.max_dose_ml));
    set(p, "max_daily_ml", num(`${id}.max_daily_ml`, LIMITS.max_daily_ml));
    set(p, "pump_ml_per_s", num(`${id}.pump_ml_per_s`, LIMITS.pump_ml_per_s, true));
    set(p, "schedule", times(`${id}.schedule`));
    set(p, "timer_s", num(`${id}.timer_s`, LIMITS.timer_s, true));
  }
  for (const [id, t] of Object.entries(s.timers) as [TimerId, TimerSettings][]) {
    if (form.has(`${id}.present`)) t.enabled = form.get(`${id}.enabled`) === "on";
    set(t, "times", times(`${id}.times`));
    set(t, "duration_s", num(`${id}.duration_s`, LIMITS.duration_s));
  }
  for (const k of ["settle_s", "max_pulse_s", "stale_after_s", "jug_low_g"] as const) {
    set(s.safety, k, num(`safety.${k}`, LIMITS[k]));
  }
  return { settings: s, errors };
}

// Flat "path: before -> after" list, for the change history.
export function diffSettings(a: unknown, b: unknown, path = ""): { path: string; from: unknown; to: unknown }[] {
  const isObj = (v: unknown): v is Record<string, unknown> => !!v && typeof v === "object" && !Array.isArray(v);
  if (isObj(a) && isObj(b)) {
    const keys = [...new Set([...Object.keys(a), ...Object.keys(b)])].sort();
    return keys.flatMap((k) => diffSettings(a[k], b[k], path ? `${path}.${k}` : k));
  }
  if (JSON.stringify(a) === JSON.stringify(b)) return [];
  return [{ path, from: a, to: b }];
}

export function showValue(v: unknown): string {
  if (v === null || v === undefined || v === "") return "—";
  if (Array.isArray(v)) return v.length ? v.join(", ") : "—";
  return String(v);
}
