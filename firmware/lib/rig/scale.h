// Turns raw scale readings (ADC millivolts) into a filtered weight in grams, with a stable flag.
// Author: Nicolás Villegas Castillo - Universidad de los Andes
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstddef>

namespace rig {

// The calibration is linear: grams = (raw - zero_raw) * g_per_count. The firmware keeps it in its own
// configuration and never uses a module tare, so a reboot cannot move the zero.
class ScaleFilter {
 public:
  static constexpr int kWindow = 10;

  // stable_band_g: the trimmed window must span at most this many grams to count as stable.
  explicit ScaleFilter(float stable_band_g = 15) : band_g_(stable_band_g) {}

  void push(float raw, uint64_t now_ms) {
    buf_[head_] = raw;
    head_ = (head_ + 1) % kWindow;
    if (count_ < kWindow) count_++;
    at_ms_ = now_ms;
  }
  void reset() { count_ = head_ = 0; }
  bool ready() const { return count_ >= kWindow / 2; }
  uint64_t at_ms() const { return at_ms_; }

  // Trimmed mean: drop the highest and lowest 20 % (spikes, someone brushing the pot).
  float raw() const {
    float s[kWindow];
    int n = sorted(s);
    int cut = n / 5;
    float sum = 0;
    for (int i = cut; i < n - cut; i++) sum += s[i];
    return n - 2 * cut > 0 ? sum / (n - 2 * cut) : 0;
  }

  // Spread of the trimmed window, in raw units.
  float spread() const {
    float s[kWindow];
    int n = sorted(s);
    int cut = n / 5;
    return n - 2 * cut > 0 ? s[n - cut - 1] - s[cut] : 0;
  }

  bool stable(float g_per_count) const {
    float g = g_per_count < 0 ? -g_per_count : g_per_count;
    return ready() && spread() * g <= band_g_;
  }

 private:
  int sorted(float* out) const {
    for (int i = 0; i < count_; i++) out[i] = buf_[i];
    std::sort(out, out + count_);
    return count_;
  }
  float buf_[kWindow] = {};
  int head_ = 0, count_ = 0;
  uint64_t at_ms_ = 0;
  float band_g_;
};

inline float toGrams(float raw, float zero_raw, float g_per_count) { return (raw - zero_raw) * g_per_count; }

}  // namespace rig
