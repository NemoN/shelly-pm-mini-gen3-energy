#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
src=components/energy_meter
cxx=${CXX:-c++}
"$cxx" -std=c++17 -Wall -Wextra -Werror -I"$src" tests/test.cpp -o "$tmp/core"
"$tmp/core"
for h in core/component core/hal core/log components/sensor/sensor components/binary_sensor/binary_sensor components/uart/uart;do
  mkdir -p "$tmp/esphome/$(dirname "$h")"
  echo '#include "stub.h"' > "$tmp/esphome/$h.h"
done
cat > "$tmp/stub.h" <<'STUB'
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
uint32_t millis();
uint32_t micros();
void delay(unsigned);
void delayMicroseconds(unsigned);
#define ESP_LOGI(tag, ...) do { printf(__VA_ARGS__); puts(""); } while (0)
#define ESP_LOGW(...) ((void)0)
#define LOG_STR(x) x
namespace esphome {
namespace setup_priority { constexpr float DATA=600; }
struct Component {
 virtual ~Component()=default;
 virtual void setup()=0;virtual void loop()=0;virtual float get_setup_priority() const=0;
 void status_set_warning(const char*){}void status_clear_warning(){}
};
namespace sensor { struct Sensor {float state{};void publish_state(float f){state=f;}}; }
namespace binary_sensor {struct BinarySensor {
 bool state{};void publish_state(bool f){state=f;}void publish_initial_state(bool f){state=f;}
};}
namespace uart {
struct Driver {
 unsigned baud{9600};unsigned get_baud_rate(){return baud;}void set_baud_rate(unsigned b){baud=b;}void load_settings(bool){}
};
struct UARTDevice {
 Driver* parent_{};size_t available();bool read_array(uint8_t*,size_t);void discard_available();
 void write_array(const uint8_t*,size_t);void flush(){}
};
}
}
STUB
"$cxx" -std=c++17 -O1 -Wall -Wextra -Wno-unused-variable -I"$src" -I"$tmp" tests/test_driver.cpp "$src/energy_meter.cpp" -o "$tmp/driver"
"$tmp/driver" > "$tmp/meter.log"
tail -1 "$tmp/meter.log"
python3 tests/test_tools.py "$tmp/meter.log"
if [ "${1:-}" = "--demo" ]; then
  mkdir -p captures/demo
  cp "$tmp"/export/wave/*-trace*.csv captures/demo/harmonics.csv
  cp "$tmp"/export/*-trace-001.csv captures/demo/start.csv
  cp "$tmp"/export/*-trace-001.svg captures/demo/start.svg
  cp "$tmp"/export/*-meter.csv captures/demo/meter.csv
fi
if [ "${1:-}" = "--harmonics" ]; then
  uv run --with 'numpy>=2,<3' python tests/test_harmonics.py "$tmp"/export/wave/*-trace*.csv
  uv run tools/harmonics.py "$tmp"/export/wave/*-trace*.csv > "$tmp"/analysis.json
fi
