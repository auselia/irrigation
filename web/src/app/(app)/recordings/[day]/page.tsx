import Link from "next/link";
import { notFound } from "next/navigation";
import { Badge, Card, PageTitle } from "@/components/ui";
import { requireMember } from "@/lib/session";
import { dayLabel, isDay } from "@/lib/recordings";
import { dayIndex, signedLinks } from "@/lib/recordings-store";

// One day's records from events_YYYYMMDD.csv; each row opens its waveform.

export default async function RecordingDayPage({ params, searchParams }: {
  params: Promise<{ day: string }>; searchParams: Promise<{ all?: string }>;
}) {
  const { day } = await params;
  const { all } = await searchParams;
  if (!isDay(day)) notFound();
  const { supabase: db, t } = await requireMember();
  const rows = await dayIndex(db, day);
  if (!rows) notFound();
  const shown = (all ? rows : rows.filter((r) => r.type === "event")).slice().reverse();
  const links = await signedLinks(db, [`watch_${day}.bin`, `events_${day}.csv`]);

  return (
    <>
      <p className="mb-2 text-sm"><Link href="/recordings" className="underline">← {t.recordingsTitle}</Link></p>
      <PageTitle sub={`${rows.filter((r) => r.type === "event").length} ${t.recEvents.toLowerCase()} · ${rows.filter((r) => r.type === "baseline").length} ${t.recBaselines.toLowerCase()}`}>
        {dayLabel(day)}
      </PageTitle>
      <div className="mb-4 flex flex-wrap gap-x-4 gap-y-2 text-sm">
        <Link href={all ? `/recordings/${day}` : `/recordings/${day}?all=1`} className="underline">
          {all ? t.recHideBaselines : t.recShowBaselines}
        </Link>
        <span className="text-ink2">{t.recDownloadDay}:</span>
        {[...links].map(([name, url]) => <a key={name} href={url} className="font-mono underline">{name}</a>)}
      </div>
      <Card>
        <div className="overflow-x-auto">
          <table className="w-full text-sm">
            <thead className="text-left text-ink2">
              <tr className="border-b border-border">
                <th className="py-2 pr-4 font-medium">{t.recTime}</th>
                <th className="py-2 pr-4 font-medium">{t.recType}</th>
                <th className="py-2 pr-4 text-right font-medium">ch1 dry</th>
                <th className="py-2 pr-4 text-right font-medium">ch2 control</th>
                <th className="py-2 font-medium">{t.recFlags}</th>
              </tr>
            </thead>
            <tbody>
              {shown.map((r) => (
                <tr key={r.unix_ms} className="border-b border-border last:border-0">
                  <td className="py-2 pr-4">
                    <Link href={`/recordings/${day}/${r.unix_ms}`} className="font-mono underline">{r.time}</Link>
                  </td>
                  <td className="py-2 pr-4 text-ink2">{r.type === "event" ? t.recTypeEvent : t.recTypeBaseline} #{r.seq}</td>
                  <td className="py-2 pr-4 text-right">{r.peak1_mV.toFixed(0)} mV</td>
                  <td className="py-2 pr-4 text-right">{r.peak2_mV.toFixed(0)} mV</td>
                  <td className="py-2">
                    <span className="flex gap-1">
                      {(r.wake1 || r.wake2) ? <Badge tone="warn">WAKE</Badge> : null}
                      {(r.big1 || r.big2) ? <Badge tone="down">BIG</Badge> : null}
                    </span>
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      </Card>
    </>
  );
}
