// The lab is in Chile. Everything is stored in UTC; people read and type local times.
export const LAB_TZ = "America/Santiago";

const parts = (d: Date) =>
  Object.fromEntries(
    new Intl.DateTimeFormat("en-CA", {
      timeZone: LAB_TZ, year: "numeric", month: "2-digit", day: "2-digit",
      hour: "2-digit", minute: "2-digit", second: "2-digit", hourCycle: "h23",
    }).formatToParts(d).map((p) => [p.type, p.value]),
  );

// YYYY-MM-DD of the lab's local day.
export function labDay(d: Date): string {
  const p = parts(d);
  return `${p.year}-${p.month}-${p.day}`;
}

// The UTC instant of local midnight that starts `day` (YYYY-MM-DD) in the lab's time zone.
export function labMidnight(day: string): Date {
  const [y, m, d] = day.split("-").map(Number);
  // Start from UTC midnight and correct by the zone offset at that moment (twice, for DST edges).
  let t = Date.UTC(y, m - 1, d);
  for (let i = 0; i < 2; i++) {
    const p = parts(new Date(t));
    const asUtc = Date.UTC(+p.year, +p.month - 1, +p.day, +p.hour, +p.minute, +p.second);
    t -= asUtc - Date.UTC(y, m - 1, d);
  }
  return new Date(t);
}

export function fmtTime(iso: string | Date, lang: "es" | "en" = "es"): string {
  return new Intl.DateTimeFormat(lang === "es" ? "es-CL" : "en-GB", {
    timeZone: LAB_TZ, hour: "2-digit", minute: "2-digit", hourCycle: "h23",
  }).format(new Date(iso));
}

export function fmtDateTime(iso: string | Date, lang: "es" | "en" = "es"): string {
  return new Intl.DateTimeFormat(lang === "es" ? "es-CL" : "en-GB", {
    timeZone: LAB_TZ, day: "numeric", month: "short", hour: "2-digit", minute: "2-digit", hourCycle: "h23",
  }).format(new Date(iso));
}

export function ago(iso: string | null | undefined, now = Date.now()): number | null {
  if (!iso) return null;
  const t = new Date(iso).getTime();
  return Number.isNaN(t) ? null : Math.max(0, Math.round((now - t) / 1000));
}

// The request's "now". Server pages render once per request, so reading the clock there is fine;
// this keeps it in one place.
export const nowMs = () => Date.now();
export const daysAgo = (n: number) => new Date(nowMs() - n * 86400_000);
