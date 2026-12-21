#include "energy_meter.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace esphome::energy_meter {
static const char *const TAG = "energy_meter";
// See BL0942 v1.10, sections 1.6, 2.6 and 3.2. Never change gain or anti-creep.
static constexpr uint32_t SPEEDS[] = {9600, 38400, 4800, 19200};
static constexpr uint32_t TARGET_MODE = 0x387 | 0x10;  // 38.4 kBd, abs energy, AC FAST, 50 Hz
static constexpr uint8_t HALF_CYCLE = 0;              // 10 ms at 50 Hz

void Meter::setup() {
  ready_->publish_initial_state(false);
  armed_->publish_initial_state(false);
  available_->publish_initial_state(false);
  wait_from_ = millis();
  wait_ms_ = 350;
}

void Meter::cancel() {
  wave_only_ = timed_request_ = false;
  streaming_ = false;
  trace_.clear();
  armed_->publish_state(false);
  available_->publish_state(false);
}

void Meter::arm(uint32_t level) {
  if (!online_ || streaming_ || trace_.running || !level) return;
  if (trace_.complete) cancel();
  trace_.arm(level);
  armed_->publish_state(true);
}

void Meter::capture() {
  if (!online_ || streaming_ || trace_.running) return;
  if (trace_.complete) cancel();
  trace_.start(micros());
  armed_->publish_state(false);
}

void Meter::capture_wave() {
  if (!online_ || streaming_ || trace_.running) return;
  cancel();
  // Ignore a pending reply from before the command. Do not mix the
  // pre-trigger history (receipt time) with request-time samples.
  wave_only_ = true;
  phase_step_ = 0;
  trace_.start(micros());
}

void Meter::replay() {
  if (!trace_.complete || streaming_) return;
  streaming_ = true;
  printed_ = 0;
  last_line_ = millis();
  ++transfer_;
  ESP_LOGI(TAG, "TRACE_BEGIN %u %u %u", unsigned(transfer_), trace_.count, trace_.before);
}

// Emit a bounded chunk after acquisition. Index each line to detect dropped
// log messages. The completed trace stays in RAM until cancelled or replaced.
void Meter::print_chunk_(uint32_t now) {
  if (!streaming_ || now - last_line_ < 40) return;
  last_line_ = now;
  if (printed_ == trace_.count) {
    ESP_LOGI(TAG, "TRACE_END %u", unsigned(transfer_));
    streaming_ = false;
    return;
  }
  char line[256];
  unsigned n = 0;
  const unsigned first = printed_;
  for (unsigned j = 0; j < 8 && printed_ < trace_.count; ++j, ++printed_) {
    const auto &s = trace_.at(printed_);
    n += snprintf(line + n, sizeof(line) - n, "%d,%c,%d ", int(trace_.offset(printed_)),
                  s.reg == FAST ? 'F' : 'W', int(s.raw));
  }
  ESP_LOGI(TAG, "TRACE_DATA %u %u %s", unsigned(transfer_), first, line);
}

void Meter::request_(uint8_t reg, uint32_t now) {
  // At most one outstanding transaction. Single register replies have no header.
  const uint8_t q[] = {READ, reg};
  pending_ = reg;
  timed_request_ = wave_only_ && reg == WAVE;
  if (timed_request_) {
    // Shift the phase periodically so an almost synchronous UART clock
    // does not repeatedly observe only the same points in each line cycle.
    // Alternate 100 fast requests and 100 requests with a small delay
    // every fifth read. A constant average delay can lock to another alias.
    if (phase_step_ >= 100 && phase_step_ % 5 == 4) delayMicroseconds(191);
    if (++phase_step_ == 200) phase_step_ = 0;
    request_us_ = micros();
  }
  sent_ = now;
  write_array(q, sizeof(q));
}

void Meter::write_reg_(uint8_t reg, uint32_t val) {
  uint8_t b[] = {WRITE, reg, uint8_t(val), uint8_t(val >> 8), uint8_t(val >> 16), 0};
  b[5] = checksum(0, b, 5);
  write_array(b, sizeof(b));
  flush();
  delay(1);  // configuration only, never on the sampling path
}

void Meter::set_speed_(uint32_t baud) {
  if (parent_->get_baud_rate() != baud) {
    parent_->set_baud_rate(baud);
    parent_->load_settings(false);
  }
  discard_available();
}

void Meter::error_(uint32_t now) {
  pending_ = 0;
  ++errors_;
  discard_available();
  wait_from_ = now;
  wait_ms_ = 25;  // allow a late response to drain before another request
  if (phase_ != Phase::RUN || ++failures_ >= 4) {
    if (phase_ == Phase::RUN) {
      online_ = false;
      ready_->publish_state(false);
      if (!trace_.complete) cancel();
      for (auto *s : {power_, apparent_, factor_, current_, voltage_, frequency_, energy_,
                      fast_peak_, wave_peak_, fast_rate_, wave_rate_}) s->publish_state(NAN);
    }
    phase_ = Phase::PROBE;
    probe_index_ = (probe_index_ + 1) % 4;
    wait_ms_ = probe_index_ == 0 ? 1500 : 80;
    if (probe_index_ == 0) {
      status_set_warning(LOG_STR("BL0942 not responding"));
      ESP_LOGW(TAG, "BL0942 measurement mode could not be verified");
    }
  }
}

void Meter::packet_(uint32_t now) {
  const auto v = calibration_.decode(buffer_);
  counter_.add(le24(buffer_ + 13), now, calibration_.per_kwh);
  const float kwh = float(counter_.pulses / double(calibration_.per_kwh));
  const float seconds = (now - stats_) / 1000.0f;
  voltage_->publish_state(v.volts);
  current_->publish_state(v.amps);
  power_->publish_state(v.watts);
  apparent_->publish_state(v.va);
  factor_->publish_state(v.pf);
  frequency_->publish_state(v.hz);
  energy_->publish_state(kwh);
  fast_rate_->publish_state(fast_n_ / seconds);
  wave_rate_->publish_state(wave_n_ / seconds);
  fast_peak_->publish_state(fast_n_ ? float(peak_f_) : NAN);
  wave_peak_->publish_state(wave_n_ ? float(peak_w_) : NAN);
  uart_errors_->publish_state(errors_);
  discontinuities_->publish_state(counter_.gaps);
  if (logging_) {
    ESP_LOGI(TAG, "METER_CSV %u,%.3f,%.6f,%.3f,%.3f,%.2f,%.3f,%.7f,%u,%u,%u,%u",
             unsigned(now), v.volts, v.amps, v.watts, v.va, v.pf, v.hz, kwh,
             unsigned(peak_f_), unsigned(peak_w_), unsigned(errors_), unsigned(counter_.gaps));
  }
  if (!online_) ready_->publish_state(true);
  online_ = true;
  packet_time_ = now;
  stats_ = now;
  fast_n_ = wave_n_ = peak_f_ = peak_w_ = 0;
}

void Meter::accept_(uint8_t reg, uint32_t now) {
  const uint32_t val = le24(buffer_);
  switch (phase_) {
    case Phase::PROBE:
      if (val > 1023 || (val & 3) != 3) return error_(now);
      mode_read_ = val;
      phase_ = Phase::CONFIRM;
      return;
    case Phase::CONFIRM:
      if (val != mode_read_) return error_(now);
      // The meter may still be at the fast rate after an ESP-only reboot.
      write_reg_(LOCK, 0x55);
      write_reg_(CYCLE, HALF_CYCLE);
      write_reg_(MODE, TARGET_MODE);
      set_speed_(38400);
      write_reg_(LOCK, 0);
      phase_ = Phase::VERIFY_MODE;
      return;
    case Phase::VERIFY_MODE:
      if (val != TARGET_MODE) return error_(now);
      phase_ = Phase::VERIFY_CYCLE;
      return;
    case Phase::VERIFY_CYCLE:
      if (val != HALF_CYCLE) return error_(now);
      phase_ = Phase::RUN;
      fast_n_ = wave_n_ = failures_ = 0;
      peak_f_ = peak_w_ = 0;
      packet_time_ = last_good_ = last_packet_ = stats_ = now;
      last_fast_ = now - 10;
      status_clear_warning();
      ESP_LOGI(TAG, "BL0942 running at 38400 baud. MODE and FAST cycle verified.");
      return;
    case Phase::RUN:
      break;
  }
  failures_ = 0;
  last_good_ = now;
  if (reg == PACKET) { packet_(now); return; }
  const int32_t raw = reg == FAST ? int32_t(val) : signed_bits(val, 20);

  if (reg == FAST) {
    ++fast_n_;
    peak_f_ = std::max(peak_f_, val);
  } else {
    ++wave_n_;
    peak_w_ = std::max(peak_w_, uint32_t(std::abs(raw)));
  }
  if (trace_.complete || (wave_only_ && !timed_request_)) return;
  const bool waiting = trace_.armed;
  trace_.push(wave_only_ ? request_us_ : micros(), reg, raw);
  if (waiting && !trace_.armed) armed_->publish_state(false);
  if (trace_.complete) {
    wave_only_ = false;
    available_->publish_state(true);
    replay();
  }
}

void Meter::loop() {
  uint32_t now = millis();
  print_chunk_(now);
  if (phase_ == Phase::RUN && (now - last_good_ > 250 || now - packet_time_ > 3500)) {
    failures_ = 4;
    return error_(now);
  }
  if (wait_ms_) {
    if (now - wait_from_ < wait_ms_) return;
    wait_ms_ = 0;
    discard_available();
  }
  if (pending_) {
    const uint8_t len = pending_ == PACKET ? 23 : 4;
    const auto avail = available();
    if (avail < len) {
      if (now - sent_ > 40) error_(now);
      return;
    }
    uint8_t reg = pending_;
    pending_ = 0;
    if (avail != len || now - sent_ > 40 || !read_array(buffer_, len) || !valid(reg, buffer_, len))
      return error_(now);
    accept_(reg, now);
    if (wait_ms_) return;
    now = millis();
  }
  if (phase_ == Phase::PROBE) set_speed_(SPEEDS[probe_index_]);
  if (phase_ != Phase::RUN) return request_(phase_ == Phase::VERIFY_CYCLE ? CYCLE : MODE, now);
  // Keep the 1 Hz metering packet active in both acquisition modes.
  if (!wave_only_ && now - last_fast_ >= 10) {
    last_fast_ = now;
    request_(FAST, now);
  } else if (now - last_packet_ >= 1000) {
    last_packet_ = now;
    request_(PACKET, now);
  } else {
    request_(WAVE, now);
  }
}
}  // namespace esphome::energy_meter
