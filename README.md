# Shelly PM Mini Gen3 energy monitor

**English** · [Deutsch](README.de.md)

Measure how much energy a load uses and see what happens when it starts. This independent ESPHome firmware sends readings to Home Assistant about once per second. It also records short current traces for offline analysis on your computer.

**Target** — Shelly **PM Mini Gen3** (MiniPMG3, S3PM-001PCEU16), ESP32-C3, BL0942, 50 Hz, Shelly 2.2.0 partition layout. The 1PM Mini and EM Gen3 use different hardware.

**Status** — Compiled for ESP32-C3 and tested with simulated UART traffic. Calibration, capture rates and device recognition still need verification on a physical unit. Use for experiments only. Keep billing and protection independent of this firmware.

![Simulated startup. FAST envelope above and current samples around the trigger below.](docs/example.svg)

*Simulated data from the driver test. The dashed line marks the trigger. Both plots use raw chip counts.*

## What you can measure

| Output | Measurement |
|---|---|
| Home Assistant | RMS voltage and current, signed active power, apparent power, power factor magnitude, frequency and absolute energy in kWh |
| Diagnostics | Board temperature, FAST and waveform peaks, actual read rates, UART errors and energy counter discontinuities |
| Trace | Up to 256 samples before the trigger and three seconds of timestamped FAST and I_WAVE samples after it |
| Desktop tools | Meter and trace CSV files, SVG plots and experimental comparison with labeled examples |

The [Make project](https://www.heise.de/-11490992) uses a Shelly EM Gen3 with an ADE7953. This PM Mini reads a BL0942 over UART. At 38,400 baud, at most 640 single-register reads per second fit on the wire **across both channels**, before overhead. The firmware does not measure synchronized voltage and current waveforms or phase angle. For a stable periodic load it can estimate selected current harmonics offline. The fast trace cannot establish instantaneous watts.

## Try it without hardware

Run from the repository root with a POSIX shell, C++17 compiler and Python 3.10 or later. The startup tools use the Python standard library. The optional harmonic analysis uses NumPy through [uv](https://docs.astral.sh/uv/).

```sh
./tests/run.sh --demo
python3 tools/meter.py analyze captures/demo/start.csv
python3 tools/meter.py plot captures/demo/start.csv
```

Open `captures/demo/start.svg`. The demo also writes simulated `meter.csv` and `harmonics.csv` files. Running the demo again replaces those four files.

## Estimate current harmonics

With the [log reader](#record-a-start) running and a steady load, press **Capture harmonics**. For three seconds the meter dedicates the fast reads to I_WAVE while normal energy packets continue. FAST peaks are unavailable for intervals with no FAST samples. Use the resulting trace in place of the demo file below.

```sh
uv run tools/harmonics.py captures/demo/harmonics.csv
```

The [experimental fit](docs/analysis.md#periodic-current-harmonics) estimates H3, H5, H7 and H9 as percentages of the fundamental over repeated line cycles. It cannot resolve a single startup transient. H7 and H9 in particular depend on the signal repeating reliably. The method has only been tested on simulated signals.

## Set up the meter

> [!WARNING]
> Mains voltage can be fatal. Have a qualified electrician handle installation. Never connect USB or serial equipment to a mains-connected unit. Read the [hardware and build notes](docs/setup.md) before flashing.

1. Verify the model, bootloader and partition layout. [Build the application](docs/setup.md) with unique credentials for this device. A normal ESPHome binary is unsuitable for the stock Shelly updater.
2. Connect **Energy PM** through the [ESPHome integration](https://www.home-assistant.io/integrations/esphome/). Wait for **Meter online**. Compare readings against a reference meter before relying on them.
3. For a consumption-only circuit, select **Energy** under individual devices in the Home Assistant Energy dashboard. This counter starts at zero on ESP restart and counts both flow directions positively. See [counter behavior and calibration](docs/setup.md#energy-and-calibration).

## Record a start

Connect the log reader from the repository root using the device's private ESPHome configuration. Replace `energy-pm.local` with the device IP if needed.

```sh
uv run --with esphome==2026.12.2 esphome logs energy-pm.yaml --device energy-pm.local --no-states 2>&1 | python3 tools/meter.py record captures
```

1. Enable **Log meter readings** for an optional continuous CSV. The switch defaults to off.
2. Observe **FAST peak** at idle and under load. Set **FAST trigger level** between the two in raw counts. Return to idle.
3. Press **Arm next start**, wait at least one second, then switch on one load for at least three seconds. Alternatively, **Capture now** starts immediately.
4. Wait for the trace filename in the terminal. **Replay capture** retransmits the last recording. See the [analysis guide](docs/analysis.md) to plot a trace, compare examples and understand the limits.

## References

The design takes inspiration from [Make's Shelly fingerprinting project](https://github.com/MakeMagazinDE/Shelly-Fingerprinting). This repository includes its own ESPHome component and Python tools. The [source notes](docs/setup.md#sources) cover the metering chip, partition table, [third-party license](third-party/free-shelly-ota/LICENSE) and [notice](third-party/free-shelly-ota/NOTICE).
