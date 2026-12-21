#pragma once
#include "esphome/core/component.h"
#include "esphome/components/uart/uart.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/binary_sensor/binary_sensor.h"
#include "meter_core.h"

namespace esphome::energy_meter {
class Meter : public Component, public uart::UARTDevice {
 public:
  void setup() override;
  void loop() override;
  float get_setup_priority() const override { return setup_priority::DATA; }
  void set_references(float u, float i) { calibration_.set(u, i); }
  void arm(uint32_t level);
  void capture();
  void capture_wave();
  void replay();
  void cancel();
  void set_logging(bool enabled) { logging_ = enabled; }
  void set_ready(binary_sensor::BinarySensor *s) { ready_ = s; }
  void set_armed(binary_sensor::BinarySensor *s) { armed_ = s; }
  void set_available(binary_sensor::BinarySensor *s) { available_ = s; }
#define METER_CHANNEL(id) \
  sensor::Sensor *id##_ = nullptr; \
  void set_##id(sensor::Sensor *s) { id##_ = s; }
  METER_CHANNEL(voltage)
  METER_CHANNEL(current)
  METER_CHANNEL(power)
  METER_CHANNEL(apparent)
  METER_CHANNEL(factor)
  METER_CHANNEL(frequency)
  METER_CHANNEL(energy)
  METER_CHANNEL(fast_peak)
  METER_CHANNEL(wave_peak)
  METER_CHANNEL(fast_rate)
  METER_CHANNEL(wave_rate)
  METER_CHANNEL(uart_errors)
  METER_CHANNEL(discontinuities)
#undef METER_CHANNEL

 protected:
  enum class Phase { PROBE, CONFIRM, VERIFY_MODE, VERIFY_CYCLE, RUN };
  Phase phase_{Phase::PROBE};
  Calibration calibration_{};
  Counter counter_{};
  Capture trace_{};
  binary_sensor::BinarySensor *ready_{nullptr}, *armed_{nullptr}, *available_{nullptr};
  uint32_t sent_{0}, last_good_{0}, last_fast_{0}, last_packet_{0}, stats_{0};
  uint32_t errors_{0}, fast_n_{0}, wave_n_{0}, mode_read_{0}, peak_f_{0}, peak_w_{0};
  uint32_t wait_from_{0}, wait_ms_{0}, last_line_{0}, transfer_{0}, packet_time_{0};
  uint8_t buffer_[23]{}, pending_{0}, probe_index_{0};
  unsigned failures_{0}, printed_{0};
  bool wave_only_{false}, timed_request_{false};
  uint32_t request_us_{0};
  uint8_t phase_step_{0};
  bool logging_{false}, streaming_{false}, online_{false};
  void request_(uint8_t reg, uint32_t now);
  void write_reg_(uint8_t reg, uint32_t val);
  void set_speed_(uint32_t baud);
  void error_(uint32_t now);
  void accept_(uint8_t reg, uint32_t now);
  void packet_(uint32_t now);
  void print_chunk_(uint32_t now);
};
}  // namespace esphome::energy_meter
