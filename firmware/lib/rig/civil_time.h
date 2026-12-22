// Converts UTC dates and ISO 8601 timestamps to seconds since 1970. newlib has no timegm.
// Author: Nicolás Villegas Castillo - Universidad de los Andes
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace rig {

// Days from 1970-01-01 to a proleptic Gregorian date. Algorithm: H. Hinnant, "days_from_civil".
inline int64_t daysFromCivil(int y, int m, int d) {
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return (int64_t)era * 146097 + (int64_t)doe - 719468;
}

inline int64_t utcSeconds(int y, int mo, int d, int h, int mi, int s) {
  return daysFromCivil(y, mo, d) * 86400 + h * 3600 + mi * 60 + s;
}

// Reads "2026-11-29T14:05:00Z", "...00.123+00:00" or "...00-03:00". Returns 0 if it is not a timestamp.
inline int64_t parseIso8601(const char* s) {
  int y, mo, d, h, mi, sec;
  if (!s || sscanf(s, "%4d-%2d-%2dT%2d:%2d:%2d", &y, &mo, &d, &h, &mi, &sec) != 6) return 0;
  int64_t t = utcSeconds(y, mo, d, h, mi, sec);
  const char* tz = strlen(s) > 19 ? strpbrk(s + 19, "+-Z") : nullptr;
  if (tz && *tz != 'Z') {
    int oh = 0, om = 0;
    sscanf(tz + 1, "%2d:%2d", &oh, &om);
    t -= (*tz == '+' ? 1 : -1) * (oh * 3600 + om * 60);
  }
  return t;
}

}  // namespace rig
