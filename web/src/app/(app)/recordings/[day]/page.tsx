import Link from "next/link";
import { notFound } from "next/navigation";
import { Card, PageTitle } from "@/components/ui";
import DayRecords, { type DayRow } from "@/components/day-records";
import { requireMember } from "@/lib/session";
import { dayLabel, isDay, preview, readRecords } from "@/lib/recordings";
import { dayBinary, dayIndex, signedLinks } from "@/lib/recordings-store";

// One day's records from events_YYYYMMDD.csv, each with a small waveform preview from
// watch_YYYYMMDD.bin; each row opens its record, and rows can be downloaded as a ZIP of CSVs.

export default async function RecordingDayPage({ params, searchParams }: {
  params: Promise<{ day: string }>; searchParams: Promise<{ all?: string }>;
}) {
  const { day } = await params;
  const { all } = await searchParams;
  if (!isDay(day)) notFound();
  const { supabase: db, t } = await requireMember();
  const [index, bin] = await Promise.all([dayIndex(db, day), dayBinary(db, day)]);
  if (!index) notFound();
  const shownIndex = (all ? index : index.filter((r) => r.type === "event")).slice().reverse();
  const recs = bin ? readRecords(bin, new Set(shownIndex.map((r) => r.unix_ms))) : [];
  const previews = new Map(recs.map((r) => [r.unix_ms, preview(r)]));
  const rows: DayRow[] = shownIndex.map((r) => ({
    unix_ms: r.unix_ms, time: r.time, type: r.type, seq: r.seq, peak1: r.peak1_mV, peak2: r.peak2_mV,
    wake: !!(r.wake1 || r.wake2), big: !!(r.big1 || r.big2), preview: previews.get(r.unix_ms) ?? [],
  }));
  const links = await signedLinks(db, [`watch_${day}.bin`, `events_${day}.csv`]);
  const nEvents = index.filter((r) => r.type === "event").length;

  return (
    <>
      <p className="mb-2 text-sm"><Link href="/recordings" className="underline">← {t.recordingsTitle}</Link></p>
      <PageTitle sub={`${nEvents} ${t.recEvents.toLowerCase()} · ${index.length - nEvents} ${t.recBaselines.toLowerCase()}`}>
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
        <DayRecords day={day} rows={rows} binUrl={links.get(`watch_${day}.bin`) ?? null} labels={{
          time: t.recTime, type: t.recType, preview: t.recPreview, flags: t.recFlags, event: t.recTypeEvent,
          baseline: t.recTypeBaseline, selectAll: t.recSelectAll, downloadSelected: t.recDownloadSelected,
          downloadAllDay: t.recDownloadAllDay, preparing: t.recPreparing, failed: t.recZipFailed,
        }} />
      </Card>
    </>
  );
}
