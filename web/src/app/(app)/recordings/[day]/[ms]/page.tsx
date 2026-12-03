import Link from "next/link";
import { notFound } from "next/navigation";
import { Card, PageTitle, Stat } from "@/components/ui";
import { CopyBox, SpectrumChart, WaveChart } from "@/components/record-charts";
import { requireMember } from "@/lib/session";
import { fmtDateTime } from "@/lib/time";
import { CH_NAMES, aiBriefing, centered, dayLabel, findRecord, isDay, spectrum, summary } from "@/lib/recordings";
import { dayBinary, dayIndex } from "@/lib/recordings-store";

// One record: both channels' waveforms, their spectra after the trigger, the numbers watchlib.py
// computes, a CSV download and a ready-made briefing for an AI chat.

const COLORS = ["var(--chart-1)", "var(--chart-2)"];

export default async function RecordPage({ params }: { params: Promise<{ day: string; ms: string }> }) {
  const { day, ms } = await params;
  if (!isDay(day) || !/^\d{10,16}$/.test(ms)) notFound();
  const { supabase: db, t, lang } = await requireMember();
  const [rows, bin] = await Promise.all([dayIndex(db, day), dayBinary(db, day)]);
  const r = bin ? findRecord(bin, Number(ms)) : null;
  if (!rows || !r) notFound();

  const sums = r.channels.map((c) => summary(r, c));
  const xs = r.channels.map((c) => centered(r, c));
  const series = r.channels.map((c, i) => ({ key: `ch${c.channel}`, label: CH_NAMES[c.channel] ?? `ch${c.channel}`, color: COLORS[i % 2] }));
  const wave = Array.from(xs[0], (_, k) => {
    const p: Record<string, number> = { t: Number((((k - r.n_pre) * 90) / 100).toFixed(2)) };
    xs.forEach((x, i) => { p[series[i].key] = Number(x[k].toFixed(2)); });
    return p as { t: number } & Record<string, number>;
  });
  const specs = xs.map((x) => spectrum(x.slice(r.n_pre, r.n_pre + 1024)));
  const spec = specs[0].slice(1).map((s, k) => {
    const p: Record<string, number> = { khz: Number(s.khz.toFixed(1)) };
    specs.forEach((sp, i) => { p[series[i].key] = Math.max(sp[k + 1].mag, 1e-3); });
    return p as { khz: number } & Record<string, number>;
  });

  // Neighbours in the same kind (events step through events, references through references).
  const same = rows.filter((x) => x.type === r.type);
  const at = same.findIndex((x) => x.unix_ms === r.unix_ms);
  const prev = same[at - 1], next = same[at + 1];

  return (
    <>
      <p className="mb-2 text-sm"><Link href={`/recordings/${day}`} className="underline">← {dayLabel(day)}</Link></p>
      <PageTitle sub={`${fmtDateTime(new Date(r.unix_ms), lang)} · ${r.type === "event" ? t.recTypeEvent : t.recTypeBaseline} #${r.counter}`}>
        {r.type === "event" ? t.recTypeEvent : t.recTypeBaseline} {rows[rows.findIndex((x) => x.unix_ms === r.unix_ms)]?.time}
      </PageTitle>
      <div className="mb-4 flex gap-4 text-sm">
        {prev ? <Link href={`/recordings/${day}/${prev.unix_ms}`} className="underline">← {t.recPrev}</Link> : <span className="text-ink2">← {t.recPrev}</span>}
        {next ? <Link href={`/recordings/${day}/${next.unix_ms}`} className="underline">{t.recNext} →</Link> : <span className="text-ink2">{t.recNext} →</span>}
      </div>

      <div className="grid gap-4 sm:grid-cols-2">
        {r.channels.map((c, i) => (
          <Card key={c.channel} title={CH_NAMES[c.channel] ?? `ch${c.channel}`}>
            <div className="grid grid-cols-3 gap-3">
              <Stat label={t.recLargest} value={sums[i].peak_mv.toFixed(0)} unit="mV" />
              <Stat label={t.recNoise} value={sums[i].noise_mv.toFixed(1)} unit="mV rms" />
              <Stat label={t.recDuration} value={sums[i].dur_us.toFixed(0)} unit="µs" />
              <Stat label={t.recFreq} value={sums[i].f_peak_khz.toFixed(0)} unit="kHz" />
              <Stat label={t.recClipped} value={sums[i].clipped} />
              <Stat label={t.recFlags} value={<span className="text-sm">{[sums[i].wake && "WAKE", sums[i].big && "BIG"].filter(Boolean).join(" ") || "—"}</span>} />
            </div>
          </Card>
        ))}
      </div>

      <Card title={t.recWaveform} className="mt-4"><WaveChart data={wave} series={series} /></Card>
      <Card title={t.recSpectrum} className="mt-4"><SpectrumChart data={spec} series={series} /></Card>

      <Card title={t.recAskAi} className="mt-4">
        <p className="mb-3 text-sm text-ink2">{t.recAskAiHelp}</p>
        <a href={`/recordings/${day}/${ms}/csv`} className="mb-3 inline-block text-sm underline">{t.recDownloadCsv}</a>
        <CopyBox text={aiBriefing(r, day, sums)} copyLabel={t.recCopy} copiedLabel={t.recCopied} />
      </Card>
    </>
  );
}
