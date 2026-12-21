#include "meter_core.h"
#include <cassert>
#include <cstdio>

using namespace esphome::energy_meter;
int main() {
  Calibration cal;
  cal.set(15883.34116f, 251065.6814f);
  assert(std::abs(cal.p - 623.027f) < 0.1f);
  assert(std::abs(cal.per_kwh - 5347.48f) < 0.1f);
  Counter counter;
  counter.add(0xfffffe, UINT32_MAX-499, cal.per_kwh);
  counter.add(3, 500, cal.per_kwh);
  assert(counter.pulses == 5 && counter.gaps == 0);
  counter.add(0, 1500, cal.per_kwh);
  counter.add(2, 2500, cal.per_kwh);
  assert(counter.pulses == 7 && counter.gaps == 1);
  counter.add(90000, 3500, cal.per_kwh);
  counter.add(90001, 400000, cal.per_kwh);
  assert(counter.pulses == 7 && counter.gaps == 3);
  assert(signed_bits(0x80000, 20) == -524288 && signed_bits(0xffffff, 24) == -1);
  uint8_t b[23]{};
  auto set = [&](int pos, int v) {
    for (int i = 0; i < 3; ++i) b[pos + i] = uint32_t(v) >> (8*i);
  };
  auto empty = cal.decode(b);
  assert(std::isnan(empty.pf) && std::isnan(empty.hz));
  set(1, 251066);
  set(4, 3653168);
  set(10, -71648);
  set(16, 20000);
  auto values = cal.decode(b);
  assert(std::abs(values.volts - 230) < 0.01 && std::abs(values.amps - 1) < 0.001);
  assert(std::abs(values.watts + 115) < 0.01 && std::abs(values.pf - 50) < 0.01);
  assert(values.hz == 50);
  set(10, 300000);
  assert(std::isnan(cal.decode(b).pf));

  Capture trace;
  trace.arm(100);
  trace.push(0, FAST, 120);
  assert(!trace.running);
  for (int i = -500; i < 0; ++i) trace.push(uint32_t(i * 1700), FAST, 90);
  trace.push(0, WAVE, 300);
  assert(trace.armed);
  trace.push(1700, FAST, 100);
  assert(trace.running && !trace.armed && trace.before == Capture::PRE);
  for (unsigned i = 2; i < 2000; ++i) trace.push(i * 1700, WAVE, -1);
  assert(trace.complete && trace.offset(0) == -256 * 1700);
  assert(trace.offset(trace.before) == 0 && trace.offset(trace.count-1) >= 3000000);
  assert(trace.count < Capture::SIZE);
  trace.clear();
  trace.start(UINT32_MAX-100);
  trace.push(0, WAVE, -10);
  assert(trace.offset(0) == 101);
  puts("PASS calibration, sign, power factor, energy reset, rollover, gaps, trigger and capture");
}
