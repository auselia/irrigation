// Defines the shared state and helpers of app.h.
// Author: Nicolás Villegas Castillo - Universidad de los Andes
#include "app.h"

#include <esp_timer.h>

namespace app {

rig::Controller ctl;
Preferences prefs;
int32_t applied_version = 0;

uint64_t nowMs() { return (uint64_t)(esp_timer_get_time() / 1000); }

std::string isoUtc(time_t t) {
  char buf[24];
  struct tm tm;
  gmtime_r(&t, &tm);
  strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &tm);
  return buf;
}

rig::ClockInfo clockInfo() {
  rig::ClockInfo c;
  time_t t = time(nullptr);
  if (t < kValidAfter) return c;
  struct tm lt;
  localtime_r(&t, &lt);
  c.known = true;
  c.utc_s = t;
  c.day = lt.tm_year * 1000 + lt.tm_yday;
  c.minute = lt.tm_hour * 60 + lt.tm_min;
  return c;
}

}  // namespace app
