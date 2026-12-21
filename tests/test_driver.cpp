// Feed the real driver simulated UART frames. Host clock and electrical samples are synthetic.
#include "energy_meter.h"
#include <cassert>
#include <cstdio>
#include <vector>
#include <cmath>
using namespace esphome::energy_meter;
using namespace esphome;
uint32_t clock_us;
static unsigned corrupt=0;
static uint32_t baud, mode_reg, cyc, unlock;
static std::vector<uint8_t> rx;
static uint32_t got_at;
static unsigned start_ms;
static bool silent=false, lose_packets=false, harmonic_source=false;
uint32_t millis(){return clock_us/1000;}
uint32_t micros(){return clock_us;}
void delay(unsigned n){clock_us+=1000*n;}
void delayMicroseconds(unsigned n){clock_us+=n;}
size_t uart::UARTDevice::available(){return clock_us>=got_at?rx.size():0;}
void uart::UARTDevice::discard_available(){rx.clear();}
bool uart::UARTDevice::read_array(uint8_t *p,size_t n){
  if(available()!=n)return false;
  std::copy(rx.begin(),rx.end(),p);rx.clear();return true;
}
void uart::UARTDevice::write_array(const uint8_t *p,size_t n){
  if(parent_->baud!=baud||silent) return;
  if(n==6){
    assert(p[0]==0xa8&&p[5]==checksum(0,p,5));
    const auto value=le24(p+2);
    if(p[1]==LOCK)unlock=value;
    else if(unlock==0x55){
      if(p[1]==CYCLE)cyc=value;
      else if(p[1]==MODE){mode_reg=value;baud=38400;}
      else assert(false);
    }
    return;
  }
  assert(n==2&&p[0]==0x58);
  const uint8_t reg=p[1];
  const unsigned time=millis();
  const bool running=time>=start_ms&&time-start_ms<5000;
  const double rise = running ? std::exp(-double(time-start_ms)/180.0) : 0;
  const unsigned fast = running ? 4000 + unsigned(8000*rise) : 2000;
  const double angle = 0.000314159265*clock_us;
  const double a = 2 * 3.141592653589793 * 49.97 * (clock_us + 540.0) / 1e6;
  const int wave = harmonic_source ?
      int(40000 * (std::sin(a) + 0.20*std::sin(3*a+0.5) + 0.10*std::cos(5*a)
                  + 0.07*std::sin(7*a) - 0.04*std::cos(9*a))) :
      int(fast * 0.5 * (std::sin(angle) + 0.12*std::sin(3*angle)));
  if(reg==PACKET){
    if (lose_packets) return;
    rx.assign(23,0);rx[0]=0x55;rx[16]=0x20;rx[17]=0x4e;
    rx[4]=0x10;rx[5]=0xbe;rx[6]=0x37;
    rx[13] = uint8_t(time/1000);
    rx[1] = 0x5d; rx[2] = 0x43; rx[3] = 0x02;
    rx[10] = 0x5f; rx[11] = 0xf3;
    rx[22]=checksum(READ,rx.data(),22);
  } else {
    assert(reg==MODE||reg==CYCLE||reg==WAVE||reg==FAST);
    uint32_t v=reg==MODE?mode_reg:reg==CYCLE?cyc:reg==FAST?fast:(wave&0xfffff);
    rx={uint8_t(v),uint8_t(v>>8),uint8_t(v>>16),0};
    rx[3]=checksum(READ+reg,rx.data(),3);
  }
  if(corrupt){--corrupt;rx.back()^=0x40;}
  got_at=clock_us+(2+rx.size())*10000000/baud+75;
}
int main() {
  for (auto initial : {9600, 38400}) {
    clock_us = got_at = 0;
    rx.clear();
    baud = initial;
    mode_reg = baud == 9600 ? 0x87 : 0x397;
    cyc = 1;
    unlock = 0;
    start_ms = 3000;
    Meter m;
    uart::Driver d;
    m.parent_ = &d;
    binary_sensor::BinarySensor online, armed, saved;
    m.set_ready(&online);
    m.set_armed(&armed);
    m.set_available(&saved);
    m.set_references(15883.34116, 251065.6814);
    sensor::Sensor channels[13];
    m.set_fast_peak(channels+0); m.set_wave_peak(channels+1);
    m.set_fast_rate(channels+2); m.set_wave_rate(channels+3);
    m.set_uart_errors(channels+4); m.set_apparent(channels+5);
    m.set_factor(channels+6); m.set_voltage(channels+7); m.set_current(channels+8);
    m.set_power(channels+9); m.set_energy(channels+10); m.set_frequency(channels+11);
    m.set_discontinuities(channels+12);
    m.setup();
    auto step = [&](unsigned ms) {
      for (auto end = millis()+ms; millis()<end; clock_us+=250) m.loop();
    };
    step(2500);
    assert(online.state && !armed.state && !saved.state);
    assert(baud == 38400 && cyc == 0 && unlock == 0);
    assert(channels[2].state > 65 && channels[3].state > 120);
    assert(channels[11].state == 50 && channels[10].state > 0);
    m.set_logging(true);
    m.arm(3000);
    assert(armed.state);
    step(1600);
    assert(!armed.state && !saved.state && channels[0].state > 9000);
    step(2200);
    assert(saved.state);
    step(13000);
    m.cancel();
    assert(!saved.state);
    harmonic_source = true;
    const auto energy_before = channels[10].state;
    m.capture_wave();
    step(2500);
    assert(online.state && !saved.state && channels[10].state > energy_before);
    assert(channels[2].state == 0 && channels[3].state > 500);
    step(1000);
    assert(saved.state);
    harmonic_source = false;
    step(13000);
    assert(channels[2].state > 65 && online.state);
    m.cancel();
    m.capture_wave();
    step(200);
    m.cancel();
    step(3500);
    assert(!saved.state && channels[2].state > 65);
    m.capture();
    step(3200);
    assert(saved.state);
    m.cancel();
    corrupt = 1;
    step(1000);
    assert(online.state);
    m.arm(5000);
    silent = true;
    step(500);
    assert(!online.state && !armed.state && std::isnan(channels[9].state));
    silent = false;
    step(4000);
    assert(online.state && channels[4].state >= 1);
    lose_packets = true;
    step(4000);
    assert(!online.state);
    lose_packets = false;
    step(4000);
    assert(online.state);
  }
  puts("PASS UART recovery, cold and warm starts, invalid checksum, missing packets, capture and logging");
}
