import { describe, expect, test } from "vitest";
import { findRecord, parseIndex, recordCsv, rfftMag, LSB_MV } from "./recordings";

// Builds one version-2 record (two channels) the way scripts/watch.tcl writes it.
function record(ms: number, ch1: number[], ch2: number[], flags = 0): Uint8Array {
  const n = ch1.length;
  const buf = new ArrayBuffer(32 + 4 * n);
  const dv = new DataView(buf);
  [0x41, 0x55, 0x53, 0x45].forEach((b, i) => dv.setUint8(i, b));
  dv.setUint8(4, 2); dv.setUint8(5, 0); dv.setUint8(6, 7); dv.setUint8(7, 2);
  dv.setBigInt64(8, BigInt(ms), true);
  dv.setUint16(16, 2, true); dv.setUint16(18, n, true); dv.setUint32(20, 42, true);
  [...ch1, ...ch2].forEach((v, k) => dv.setUint16(32 + 2 * k, ((v + 16384) & 0x3fff) | flags, true));
  return new Uint8Array(buf);
}

describe("recordings", () => {
  test("finds a record by timestamp and decodes signed samples and flags", () => {
    const a = record(1000, [1, -1, 0, 5], [0, 0, 0, 0]);
    const b = record(2000, [10, -8192, 8191, 0], [3, 3, 3, 3], 1 << 14);
    const all = new Uint8Array(a.length + b.length);
    all.set(a); all.set(b, a.length);
    const r = findRecord(all.buffer, 2000)!;
    expect(r.counter).toBe(42);
    expect(r.channels).toHaveLength(2);
    expect(Array.from(r.channels[0].mv)).toEqual([10, -8192, 8191, 0].map((v) => v * LSB_MV));
    expect(r.channels[1].wake[0]).toBe(1);
    expect(findRecord(all.buffer, 3000)).toBeNull();
    expect(recordCsv(r).split("\n")[0]).toBe("t_us,ch1_mV,ch1_wake,ch1_big,ch2_mV,ch2_wake,ch2_big");
  });

  test("parses the day index", () => {
    const rows = parseIndex("unix_ms,time,type,threshold_bit,peak1_mV,peak2_mV,wake1,big1,wake2,big2,seq,fpga_count\n1,00:01:22,baseline,7,18.5,17.7,0,0,0,0,1920,8\n");
    expect(rows[0]).toMatchObject({ unix_ms: 1, type: "baseline", peak1_mV: 18.5, seq: 1920 });
  });

  test("FFT of a pure tone peaks at its bin", () => {
    const n = 64, mag = rfftMag(Array.from({ length: n }, (_, k) => Math.cos((2 * Math.PI * 5 * k) / n)));
    expect(mag.indexOf(Math.max(...mag))).toBe(5);
  });
});
