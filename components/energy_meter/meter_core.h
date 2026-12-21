#pragma once

// Pure C++ signal path. Times are unsigned milliseconds or microseconds, including wraparound.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace esphome::energy_meter {
constexpr uint8_t READ = 0x58, WRITE = 0xA8;
constexpr uint8_t WAVE = 0x01, FAST = 0x05, CYCLE = 0x16, MODE = 0x19, LOCK = 0x1D, PACKET = 0xAA;

inline uint32_t le24(const uint8_t *b) {
  return uint32_t(b[0]) | (uint32_t(b[1]) << 8) | (uint32_t(b[2]) << 16);
}
inline int32_t signed_bits(uint32_t value, unsigned bits) {
  const int32_t sign = 1 << (bits - 1);
  return int32_t(value & uint32_t(2 * sign - 1)) - ((value & sign) ? 2 * sign : 0);
}
inline uint8_t checksum(uint8_t sum, const uint8_t *bytes, unsigned n) {
  for (unsigned i = 0; i < n; ++i) sum += bytes[i];
  return uint8_t(~sum);
}
inline bool valid(uint8_t reg, const uint8_t *b, unsigned n) {
  if (reg == PACKET) return n == 23 && b[0] == 0x55 && checksum(READ, b, 22) == b[22];
  return n == 4 && checksum(READ + reg, b, 3) == b[3];
}

// Take the first absolute-energy counter as a baseline. A chip reset must
// never look like nearly 2^24 new pulses. Limit deltas by elapsed time.
struct Counter {
  uint64_t pulses{0};
  uint32_t previous{0}, time_ms{0}, gaps{0};
  bool started{false};
  void add(uint32_t value, uint32_t now, float per_kwh) {
    if (started) {
      const auto elapsed = now - time_ms;
      const uint32_t delta = (value - previous) & 0xffffffu;
      // 6 kW is a plausibility bound with headroom, not a load rating.
      const float limit = 2 + elapsed * (6.0f / 3600000) * per_kwh;
      if (elapsed <= 300000 && delta <= limit) pulses += delta;
      else ++gaps;
    }
    started = true;
    previous = value;
    time_ms = now;
  }
};

struct Values {
  float volts, amps, watts, va, pf, hz;
};
struct Calibration {
  float u, i, p, per_kwh;
  void set(float voltage, float current) {
    u = voltage;
    i = current;
    p = u * i * 3537.0f / (305978.0f * 73989.0f);
    per_kwh = p * 3600000.0f / 419430.4f;
  }
  Values decode(const uint8_t *b) const {
    const float volts = le24(b + 4) / u;
    const float amps = le24(b + 1) / i;
    const float watts = signed_bits(le24(b + 10), 24) / p;
    const float va = volts * amps;
    const float ratio = va >= 1 ? std::abs(watts) / va : NAN;
    const uint16_t period = uint16_t(b[16]) | (uint16_t(b[17]) << 8);
    return {volts, amps, watts, va, ratio <= 1.02f ? std::min(100.0f, ratio * 100) : NAN,
            period ? 1000000.0f / period : NAN};
  }
};

// The 38,400 baud link permits at most 640 single reads/s. A circular
// history keeps 256 samples before the trigger and 3 s after it.
struct Capture {
  static constexpr unsigned PRE = 256, SIZE = 2304;
  static constexpr uint32_t SPAN_US = 3000000;
  struct Sample { uint32_t us; int32_t raw; uint8_t reg; };
  std::array<Sample, SIZE> samples{};
  unsigned next{0}, count{0}, before{0};
  uint32_t trigger_us{0}, threshold{0};
  bool armed{false}, low{false}, running{false}, complete{false};
  void clear() {
    next = count = before = 0;
    armed = low = running = complete = false;
  }
  void arm(uint32_t level) {
    armed = true;
    low = false;
    threshold = level;
  }
  void start(uint32_t now) {
    before = count;
    trigger_us = now;
    running = true;
    armed = false;
  }
  const Sample &at(unsigned i) const { return samples[(next + SIZE - count + i) % SIZE]; }
  int32_t offset(unsigned i) const {
    return i < before ? -int32_t(trigger_us - at(i).us) : int32_t(at(i).us - trigger_us);
  }
  void push(uint32_t now, uint8_t reg, int32_t raw) {
    if (complete) return;
    if (armed && reg == FAST) {
      if (uint32_t(raw) < threshold) low = true;
      else if (low) start(now);
    }
    samples[next] = {now, raw, reg};
    next = (next + 1) % SIZE;
    if (running || count < PRE) ++count;
    if (running && (now - trigger_us >= SPAN_US || count == SIZE)) {
      running = false;
      complete = true;
    }
  }
};
}  // namespace esphome::energy_meter
