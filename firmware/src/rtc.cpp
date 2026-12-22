#include "rtc.h"

#include <Arduino.h>
#include <Wire.h>

#include "board.h"

namespace rtc {
namespace {
constexpr uint8_t kAddr = board::kRtcAddr, kSeconds = 0x04;
uint8_t bcd2bin(uint8_t v) { return (v >> 4) * 10 + (v & 0x0F); }
uint8_t bin2bcd(uint8_t v) { return (uint8_t)((v / 10) << 4 | (v % 10)); }
}  // namespace

bool read(time_t& utc) {
  Wire.beginTransmission(kAddr);
  Wire.write(kSeconds);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom(kAddr, (uint8_t)7) != 7) return false;
  uint8_t r[7];
  for (auto& b : r) b = Wire.read();
  if (r[0] & 0x80) return false;  // OS flag: oscillator stopped, time not valid
  struct tm t = {};
  t.tm_sec = bcd2bin(r[0] & 0x7F);
  t.tm_min = bcd2bin(r[1] & 0x7F);
  t.tm_hour = bcd2bin(r[2] & 0x3F);
  t.tm_mday = bcd2bin(r[3] & 0x3F);
  t.tm_mon = bcd2bin(r[5] & 0x1F) - 1;
  t.tm_year = bcd2bin(r[6]) + 100;
  if (t.tm_year + 1900 < 2026) return false;  // never set
  // The chip holds UTC; timegm is not in newlib, so convert by hand (days from civil).
  int y = t.tm_year + 1900, m = t.tm_mon + 1, d = t.tm_mday;
  y -= m <= 2;
  int era = (y >= 0 ? y : y - 399) / 400;
  unsigned yoe = (unsigned)(y - era * 400);
  unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  long days = era * 146097L + (long)doe - 719468L;
  utc = (time_t)days * 86400 + t.tm_hour * 3600 + t.tm_min * 60 + t.tm_sec;
  return true;
}

bool write(time_t utc) {
  struct tm t;
  gmtime_r(&utc, &t);
  Wire.beginTransmission(kAddr);
  Wire.write(kSeconds);
  Wire.write(bin2bcd(t.tm_sec));  // also clears the OS flag
  Wire.write(bin2bcd(t.tm_min));
  Wire.write(bin2bcd(t.tm_hour));
  Wire.write(bin2bcd(t.tm_mday));
  Wire.write(bin2bcd(t.tm_wday));
  Wire.write(bin2bcd(t.tm_mon + 1));
  Wire.write(bin2bcd(t.tm_year - 100));
  return Wire.endTransmission() == 0;
}
}  // namespace rtc
