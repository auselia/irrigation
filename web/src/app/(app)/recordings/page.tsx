import Link from "next/link";
import { Card, Notice, PageTitle } from "@/components/ui";
import { requireMember } from "@/lib/session";
import { fill } from "@/lib/i18n";
import { fmtDateTime } from "@/lib/time";
import { dayLabel, dayOf } from "@/lib/recordings";
import { dayIndex, listFiles, signedLinks } from "@/lib/recordings-store";

// Days with records from the Auselia watch PC (see supabase/migrations/20261203000000_recordings.sql),
// plus every raw file for direct download.

function size(n: number): string {
  if (n < 1024) return `${n} B`;
  if (n < 1024 * 1024) return `${(n / 1024).toFixed(1)} KB`;
  return `${(n / 1024 / 1024).toFixed(1)} MB`;
}

export default async function RecordingsPage() {
  const { supabase: db, t, lang } = await requireMember();
  const { files, error } = await listFiles(db);
  const days = files.map((f) => (f.name.startsWith("events_") ? dayOf(f.name) : null)).filter((d): d is string => !!d);
  const stats = await Promise.all(days.map(async (d) => {
    const rows = (await dayIndex(db, d)) ?? [];
    const ev = rows.filter((r) => r.type === "event");
    return { day: d, events: ev.length, baselines: rows.length - ev.length, peak: Math.max(0, ...ev.map((r) => Math.max(r.peak1_mV, r.peak2_mV))) };
  }));
  const links = await signedLinks(db, files.map((f) => f.name));

  return (
    <>
      <PageTitle sub={fill(t.recordingsIntro, { n: days.length })}>{t.recordingsTitle}</PageTitle>
      {error && <Notice tone="error">{t.recordingsError}</Notice>}
      <Card title={t.recDays}>
        {stats.length ? (
          <div className="overflow-x-auto">
            <table className="w-full text-sm">
              <thead className="text-left text-ink2">
                <tr className="border-b border-border">
                  <th className="py-2 pr-4 font-medium">{t.recDay}</th>
                  <th className="py-2 pr-4 text-right font-medium">{t.recEvents}</th>
                  <th className="py-2 pr-4 text-right font-medium">{t.recBaselines}</th>
                  <th className="py-2 text-right font-medium">{t.recLargest}</th>
                </tr>
              </thead>
              <tbody>
                {stats.map((s) => (
                  <tr key={s.day} className="border-b border-border last:border-0">
                    <td className="py-2 pr-4"><Link href={`/recordings/${s.day}`} className="font-mono underline">{dayLabel(s.day)}</Link></td>
                    <td className="py-2 pr-4 text-right">{s.events}</td>
                    <td className="py-2 pr-4 text-right text-ink2">{s.baselines}</td>
                    <td className="py-2 text-right text-ink2">{s.events ? `${s.peak.toFixed(0)} mV` : "—"}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        ) : (
          <p className="text-sm text-ink2">{t.recordingsEmpty}</p>
        )}
      </Card>

      <details className="mt-4 rounded-2xl border border-border bg-bg p-4">
        <summary className="cursor-pointer text-sm font-medium">{t.recAllFiles} · {files.length}</summary>
        <table className="mt-3 w-full text-sm">
          <tbody>
            {files.map((f) => (
              <tr key={f.name} className="border-b border-border last:border-0">
                <td className="py-1.5 pr-4 font-mono">
                  {links.get(f.name) ? <a href={links.get(f.name)} className="underline">{f.name}</a> : f.name}
                </td>
                <td className="py-1.5 pr-4 text-ink2">{f.updated_at ? fmtDateTime(f.updated_at, lang) : ""}</td>
                <td className="py-1.5 text-right text-ink2">{size(Number(f.metadata?.size ?? 0))}</td>
              </tr>
            ))}
          </tbody>
        </table>
      </details>
    </>
  );
}
