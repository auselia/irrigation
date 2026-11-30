import { labMidnight } from "./time";

export const MAX_EXPORT_DAYS = 92;

// Lab-local dates (YYYY-MM-DD, inclusive) -> UTC [from, to). Null if invalid or too long.
export function exportRange(from: string | null, to: string | null): { from: Date; to: Date } | null {
  const re = /^\d{4}-\d{2}-\d{2}$/;
  if (!from || !to || !re.test(from) || !re.test(to)) return null;
  const a = labMidnight(from);
  const [y, m, d] = to.split("-").map(Number);
  const next = new Date(Date.UTC(y, m - 1, d + 1)).toISOString().slice(0, 10);
  const b = labMidnight(next);
  if (Number.isNaN(a.getTime()) || Number.isNaN(b.getTime()) || b <= a) return null;
  if (b.getTime() - a.getTime() > (MAX_EXPORT_DAYS + 1) * 86400_000) return null;
  return { from: a, to: b };
}
