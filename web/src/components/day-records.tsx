"use client";

import Link from "next/link";
import { useState } from "react";
import { csvName, readRecords, recordCsv } from "@/lib/recordings";
import { makeZip } from "@/lib/zip";

// A day's records with a waveform preview each, checkboxes, and ZIP downloads of CSVs.
// The ZIP is built here in the browser from the day's .bin (fetched straight from Storage through
// a signed link), so a large day never passes through a serverless response size limit.

export type DayRow = {
  unix_ms: number; time: string; type: "event" | "baseline"; seq: number;
  peak1: number; peak2: number; wake: boolean; big: boolean; preview: number[][];
};

type Labels = {
  time: string; type: string; preview: string; flags: string; event: string; baseline: string;
  selectAll: string; downloadSelected: string; downloadAllDay: string; preparing: string; failed: string;
};

const COLORS = ["var(--chart-1)", "var(--chart-2)"];

function Spark({ series }: { series: number[][] }) {
  const w = 120, h = 32;
  const max = Math.max(1, ...series.flat().map(Math.abs));
  return (
    <svg width={w} height={h} viewBox={`0 0 ${w} ${h}`} aria-hidden="true" className="block">
      <line x1={0} x2={w} y1={h / 2} y2={h / 2} stroke="var(--border)" strokeWidth={1} />
      {series.map((pts, i) => (
        <polyline key={i} fill="none" stroke={COLORS[i % 2]} strokeWidth={1}
          points={pts.map((v, k) => `${((k / Math.max(1, pts.length - 1)) * w).toFixed(1)},${(h / 2 - (v / max) * (h / 2 - 1)).toFixed(1)}`).join(" ")} />
      ))}
    </svg>
  );
}

export default function DayRecords({ day, rows, binUrl, labels }: { day: string; rows: DayRow[]; binUrl: string | null; labels: Labels }) {
  const [picked, setPicked] = useState<Set<number>>(new Set());
  const [status, setStatus] = useState<string | null>(null);
  const events = rows.filter((r) => r.type === "event").map((r) => r.unix_ms);

  async function download(which: number[], name: string) {
    if (!binUrl || !which.length) return;
    try {
      setStatus(labels.preparing.replace("{n}", "0").replace("{total}", String(which.length)));
      const res = await fetch(binUrl);
      if (!res.ok) throw new Error(String(res.status));
      const recs = readRecords(await res.arrayBuffer(), new Set(which));
      const enc = new TextEncoder();
      const files = recs.map((r, i) => {
        if (i % 10 === 0) setStatus(labels.preparing.replace("{n}", String(i)).replace("{total}", String(recs.length)));
        return { name: csvName(day, r), data: enc.encode(recordCsv(r)) };
      });
      const blob = await makeZip(files);
      const a = Object.assign(document.createElement("a"), { href: URL.createObjectURL(blob), download: name });
      a.click();
      setTimeout(() => URL.revokeObjectURL(a.href), 10_000);
      setStatus(null);
    } catch {
      setStatus(labels.failed);
    }
  }

  const allPicked = rows.length > 0 && rows.every((r) => picked.has(r.unix_ms));
  const toggle = (ms: number) => setPicked((p) => { const n = new Set(p); if (n.has(ms)) n.delete(ms); else n.add(ms); return n; });

  return (
    <>
      <div className="mb-3 flex flex-wrap items-center gap-2 text-sm">
        <button type="button" disabled={!picked.size || !binUrl}
          onClick={() => download([...picked], `auselia_${day}_selected.zip`)}
          className="rounded-lg bg-accent px-3 py-1.5 font-semibold text-accent-ink disabled:opacity-40">
          {labels.downloadSelected}{picked.size ? ` · ${picked.size}` : ""}
        </button>
        <button type="button" disabled={!events.length || !binUrl}
          onClick={() => download(events, `auselia_${day}_events.zip`)}
          className="rounded-lg border border-border px-3 py-1.5 disabled:opacity-40">
          {labels.downloadAllDay} · {events.length}
        </button>
        {status && <span className="text-ink2">{status}</span>}
      </div>
      <div className="overflow-x-auto">
        <table className="w-full text-sm">
          <thead className="text-left text-ink2">
            <tr className="border-b border-border">
              <th className="py-2 pr-3">
                <input type="checkbox" aria-label={labels.selectAll} checked={allPicked}
                  onChange={() => setPicked(allPicked ? new Set() : new Set(rows.map((r) => r.unix_ms)))} />
              </th>
              <th className="py-2 pr-4 font-medium">{labels.time}</th>
              <th className="py-2 pr-4 font-medium">{labels.preview}</th>
              <th className="py-2 pr-4 font-medium">{labels.type}</th>
              <th className="py-2 pr-4 text-right font-medium">ch1 dry</th>
              <th className="py-2 pr-4 text-right font-medium">ch2 control</th>
              <th className="py-2 font-medium">{labels.flags}</th>
            </tr>
          </thead>
          <tbody>
            {rows.map((r) => (
              <tr key={r.unix_ms} className="border-b border-border last:border-0">
                <td className="py-1.5 pr-3">
                  <input type="checkbox" aria-label={r.time} checked={picked.has(r.unix_ms)} onChange={() => toggle(r.unix_ms)} />
                </td>
                <td className="py-1.5 pr-4">
                  <Link href={`/recordings/${day}/${r.unix_ms}`} className="font-mono underline">{r.time}</Link>
                </td>
                <td className="py-1.5 pr-4">
                  <Link href={`/recordings/${day}/${r.unix_ms}`} aria-label={r.time}><Spark series={r.preview} /></Link>
                </td>
                <td className="py-1.5 pr-4 text-ink2">{r.type === "event" ? labels.event : labels.baseline} #{r.seq}</td>
                <td className="py-1.5 pr-4 text-right">{r.peak1.toFixed(0)} mV</td>
                <td className="py-1.5 pr-4 text-right">{r.peak2.toFixed(0)} mV</td>
                <td className="py-1.5 text-xs text-ink2">{[r.wake && "WAKE", r.big && "BIG"].filter(Boolean).join(" ")}</td>
              </tr>
            ))}
          </tbody>
        </table>
      </div>
    </>
  );
}
