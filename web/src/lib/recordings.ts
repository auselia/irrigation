// Reads the files the Auselia watch PC (Nexys 4 logger, nexys4_logger/tools/watchlib.py) uploads
// to the `recordings` bucket:
//   events_YYYYMMDD.csv  one row per record of that day (the index)
//   watch_YYYYMMDD.bin   the records themselves
// Record: 32-byte header ("AUSE", version, type 0 event / 1 baseline, threshold bit, channels,
// i64 unix ms, u16 n_pre, u16 n_samples, u32 counter, 8 reserved) then, per channel, n_samples x u16
// (bits 13..0 sample as 14-bit two's complement, bit 14 WAKE_N low, bit 15 BIG_N low).
// Keep in step with watchlib.py; summary() mirrors its summary().

export const FS = 1e8 / 90; // samples per second (one sample every 90 clocks of 100 MHz)
export const LSB_MV = 0.403; // mV at the ADC per code
export const CH_NAMES: Record<number, string> = { 1: "ch1 dry", 2: "ch2 control" };

export type IndexRow = {
  unix_ms: number; time: string; type: "event" | "baseline"; threshold_bit: number;
  peak1_mV: number; peak2_mV: number; wake1: number; big1: number; wake2: number; big2: number; seq: number;
};

export type Channel = { channel: number; mv: Float64Array; wake: Uint8Array; big: Uint8Array };
export type Rec = {
  type: "event" | "baseline"; threshold_bit: number; unix_ms: number; n_pre: number; counter: number; channels: Channel[];
};

export const dayOf = (name: string) => /^(?:events|watch)_(\d{8})\.(?:csv|bin)$/.exec(name)?.[1] ?? null;
export const isDay = (d: string) => /^\d{8}$/.test(d);
export const dayLabel = (d: string) => `${d.slice(0, 4)}-${d.slice(4, 6)}-${d.slice(6, 8)}`;

export function parseIndex(text: string): IndexRow[] {
  const lines = text.trim().split(/\r?\n/);
  const head = (lines.shift() ?? "").split(",");
  return lines.filter(Boolean).map((l) => {
    const v = l.split(",");
    const o = Object.fromEntries(head.map((h, i) => [h, v[i]]));
    const n = (k: string) => Number(o[k] ?? 0);
    return {
      unix_ms: n("unix_ms"), time: o.time ?? "", type: o.type === "baseline" ? "baseline" : "event",
      threshold_bit: n("threshold_bit"), peak1_mV: n("peak1_mV"), peak2_mV: n("peak2_mV"),
      wake1: n("wake1"), big1: n("big1"), wake2: n("wake2"), big2: n("big2"), seq: n("seq"),
    };
  });
}

// Decodes the records of a day's file; `only` limits decoding to those timestamps (the others are
// skipped by their header alone).
export function readRecords(buf: ArrayBuffer, only?: Set<number>): Rec[] {
  const dv = new DataView(buf);
  const out: Rec[] = [];
  let i = 0;
  while (i + 32 <= buf.byteLength) {
    if (dv.getUint32(i, false) !== 0x41555345) throw new Error(`bad record at byte ${i}`); // "AUSE"
    const ver = dv.getUint8(i + 4), typ = dv.getUint8(i + 5), kbit = dv.getUint8(i + 6);
    const nch = ver >= 2 ? dv.getUint8(i + 7) : 1;
    const ms = Number(dv.getBigInt64(i + 8, true));
    const npre = dv.getUint16(i + 16, true), n = dv.getUint16(i + 18, true), cnt = dv.getUint32(i + 20, true);
    const start = i + 32;
    i = start + 2 * n * nch;
    if (only && !only.has(ms)) continue;
    const channels: Channel[] = [];
    for (let c = 0; c < nch; c++) {
      const mv = new Float64Array(n), wake = new Uint8Array(n), big = new Uint8Array(n);
      for (let k = 0; k < n; k++) {
        const w = dv.getUint16(start + 2 * (c * n + k), true);
        let s = w & 0x3fff;
        if (s >= 8192) s -= 16384;
        mv[k] = s * LSB_MV; wake[k] = (w >> 14) & 1; big[k] = (w >> 15) & 1;
      }
      channels.push({ channel: c + 1, mv, wake, big });
    }
    out.push({ type: typ ? "baseline" : "event", threshold_bit: kbit, unix_ms: ms, n_pre: npre, counter: cnt, channels });
  }
  return out;
}

export const findRecord = (buf: ArrayBuffer, unixMs: number): Rec | null => readRecords(buf, new Set([unixMs]))[0] ?? null;

const mean = (a: ArrayLike<number>, from: number, to: number) => {
  let s = 0;
  for (let k = from; k < to; k++) s += a[k];
  return s / Math.max(1, to - from);
};

// Waveform relative to the pre-trigger mean, in mV.
export function centered(r: Rec, ch: Channel): Float64Array {
  const m = mean(ch.mv, 0, Math.max(r.n_pre - 50, 100));
  return ch.mv.map((v) => v - m);
}

const hann = (n: number) => Array.from({ length: n }, (_, k) => 0.5 - 0.5 * Math.cos((2 * Math.PI * k) / (n - 1)));

// Magnitude of the real FFT (radix-2; n must be a power of two).
export function rfftMag(x: ArrayLike<number>): Float64Array {
  const n = x.length;
  const re = Float64Array.from(x), im = new Float64Array(n);
  for (let i = 1, j = 0; i < n; i++) {
    let bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) { [re[i], re[j]] = [re[j], re[i]]; }
  }
  for (let len = 2; len <= n; len <<= 1) {
    const a = (-2 * Math.PI) / len;
    for (let i = 0; i < n; i += len) {
      for (let k = 0; k < len / 2; k++) {
        const wr = Math.cos(a * k), wi = Math.sin(a * k);
        const ur = re[i + k], ui = im[i + k];
        const vr = re[i + k + len / 2] * wr - im[i + k + len / 2] * wi;
        const vi = re[i + k + len / 2] * wi + im[i + k + len / 2] * wr;
        re[i + k] = ur + vr; im[i + k] = ui + vi;
        re[i + k + len / 2] = ur - vr; im[i + k + len / 2] = ui - vi;
      }
    }
  }
  const out = new Float64Array(n / 2 + 1);
  for (let k = 0; k <= n / 2; k++) out[k] = Math.hypot(re[k], im[k]);
  return out;
}

// Hann-windowed spectrum of `seg`, frequencies in kHz.
export function spectrum(seg: ArrayLike<number>): { khz: number; mag: number }[] {
  const w = hann(seg.length);
  const X = rfftMag(Array.from(seg, (v, k) => v * w[k]));
  return Array.from(X, (mag, k) => ({ khz: (k * FS) / seg.length / 1e3, mag }));
}

export type Summary = { peak_mv: number; noise_mv: number; dur_us: number; f_peak_khz: number; clipped: number; wake: boolean; big: boolean };

export function summary(r: Rec, ch: Channel): Summary {
  const x = centered(r, ch);
  const npre = Math.max(r.n_pre - 50, 100);
  const pm = mean(x, 0, npre);
  let v = 0;
  for (let k = 0; k < npre; k++) v += (x[k] - pm) ** 2;
  const sd = Math.sqrt(v / npre);
  const seg = x.slice(r.n_pre, r.n_pre + 1024);
  const sp = spectrum(seg);
  let best = 2;
  for (let k = 2; k < sp.length; k++) if (sp[k].mag > sp[best].mag) best = k;
  let first = -1, last = -1, peak = 0, clipped = 0;
  x.forEach((val, k) => {
    const a = Math.abs(val);
    if (a > peak) peak = a;
    if (a > 5 * sd) { if (first < 0) first = k; last = k; }
  });
  ch.mv.forEach((m) => { if (Math.abs(m) > 1600) clipped++; });
  return {
    peak_mv: peak, noise_mv: sd, dur_us: first >= 0 ? ((last - first) / FS) * 1e6 : 0, f_peak_khz: sp[best].khz,
    clipped, wake: ch.wake.some(Boolean), big: ch.big.some(Boolean),
  };
}

// One record as CSV: time from trigger, both channels in mV (raw, as stored) and their flags.
export function recordCsv(r: Rec): string {
  const n = r.channels[0]?.mv.length ?? 0;
  const head = ["t_us", ...r.channels.flatMap((c) => [`ch${c.channel}_mV`, `ch${c.channel}_wake`, `ch${c.channel}_big`])];
  const rows = [head.join(",")];
  for (let k = 0; k < n; k++) {
    const t = (((k - r.n_pre) / FS) * 1e6).toFixed(3);
    rows.push([t, ...r.channels.flatMap((c) => [c.mv[k].toFixed(3), c.wake[k], c.big[k]])].join(","));
  }
  return rows.join("\n") + "\n";
}

// A small preview: per channel, `points` buckets over -200..1500 us from the trigger (the window
// the event page opens on), each the sample with the largest magnitude in its bucket.
export function preview(r: Rec, points = 60): number[][] {
  const from = Math.max(0, r.n_pre - Math.round(200e-6 * FS));
  const to = Math.min(r.channels[0]?.mv.length ?? 0, r.n_pre + Math.round(1500e-6 * FS));
  return r.channels.map((c) => {
    const x = centered(r, c);
    const step = (to - from) / points;
    return Array.from({ length: points }, (_, b) => {
      let best = 0;
      for (let k = Math.floor(from + b * step); k < Math.floor(from + (b + 1) * step); k++) if (Math.abs(x[k]) > Math.abs(best)) best = x[k];
      return Number(best.toFixed(1));
    });
  });
}

export const csvName = (day: string, r: Pick<Rec, "type" | "counter" | "unix_ms">) =>
  `auselia_${day}_${r.type}_${r.counter}_${new Date(r.unix_ms).toISOString().slice(11, 19).replace(/:/g, "")}Z.csv`;
