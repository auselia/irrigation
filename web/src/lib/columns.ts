// The CSV columns of docs/CONTRACT.md section 2, in order. The lab PC bridge writes the same
// list, and the website's export produces exactly these, so files from both line up.
export const WEIGHED = ["p1", "p2", "p3", "p4", "p5"] as const;
export type PlantId = (typeof WEIGHED)[number];
export const TIMERS = ["em", "l40"] as const;
export type TimerId = (typeof TIMERS)[number];

const PLANT_FIELDS = ["raw", "weight_g", "stable", "soil_moisture_pct", "soil_t_c", "soil_ec_us_cm"] as const;

export const COLUMNS: string[] = [
  "ts_utc",
  ...WEIGHED.flatMap((p) => PLANT_FIELDS.map((f) => `${p}_${f}`)),
  "jug_raw", "jug_weight_g", "air_t_c", "air_rh_pct", "air_vpd_kpa",
  ...[...WEIGHED, ...TIMERS].map((r) => `relay_${r}`),
  "lockouts",
];

export type SampleData = Record<string, number | boolean | string | null>;

function cell(v: unknown): string {
  if (v === null || v === undefined) return "";
  if (typeof v === "number") return Number.isFinite(v) ? String(v) : "";
  const s = String(v);
  // Quote anything a spreadsheet could misread; neutralise formula injection.
  const safe = /^[=+\-@\t\r]/.test(s) && typeof v === "string" ? `'${s}` : s;
  return /[",\n\r]/.test(safe) ? `"${safe.replace(/"/g, '""')}"` : safe;
}

export function csvHeader(): string {
  return COLUMNS.join(",");
}

export function csvRow(ts: string, data: SampleData): string {
  return COLUMNS.map((c) => cell(c === "ts_utc" ? ts : data[c])).join(",");
}
