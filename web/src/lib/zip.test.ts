import { describe, expect, test } from "vitest";
import { crc32, makeZip } from "./zip";

describe("zip", () => {
  test("crc32 of a known string", () => {
    expect(crc32(new TextEncoder().encode("123456789"))).toBe(0xcbf43926);
  });

  test("writes local headers, a central directory and the end record", async () => {
    const enc = new TextEncoder();
    const zip = new Uint8Array(await (await makeZip([
      { name: "a.csv", data: enc.encode("t,v\n".repeat(200)) },
      { name: "b.csv", data: enc.encode("x") },
    ])).arrayBuffer());
    const dv = new DataView(zip.buffer);
    expect(dv.getUint32(0, true)).toBe(0x04034b50);
    const end = zip.length - 22;
    expect(dv.getUint32(end, true)).toBe(0x06054b50);
    expect(dv.getUint16(end + 10, true)).toBe(2);
    expect(dv.getUint32(dv.getUint32(end + 16, true), true)).toBe(0x02014b50);
  });
});
