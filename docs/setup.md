# Setup and measurement checks

## Before you build

This is an experimental second firmware for one specific board. Verify **MiniPMG3 / S3PM-001PCEU16**, ESP32-C3, 8 MiB flash, DIO, a 50 Hz supply and the [2.2.0 partition table](../MiniPMG3-stock-2.2.0.csv). The table starts at `0xf000`. The two 3 MiB application slots start at `0x20000` and `0x400000`. A firmware version string alone cannot verify the layout or bootloader compatibility.

> [!WARNING]
> The meter is mains powered. Have a qualified electrician handle installation and removal. Never connect USB or a serial adapter while connected to mains. Read the [ESPHome electrical safety guidance](https://esphome.io/guides/physical_device_connection/).

Use a separately provisioned test unit. Keep a private backup and verify a recovery method before changing firmware. The project builds an ESPHome application for an already compatible device. Initial conversion from stock firmware is outside this project. The partition CSV describes the expected layout. It cannot convert a stock device. This configuration enables partition access and disables automatic OTA rollback.

## Build and connect

Install Python 3 and [uv](https://docs.astral.sh/uv/). Run from the repository root.

```sh
umask 077
python3 init_secrets.py
uv run --with esphome==2026.12.2 esphome config energy-pm.yaml
uv run --with esphome==2026.12.2 esphome compile energy-pm.yaml
```

[init_secrets.py](../init_secrets.py) creates a private `secrets.yaml` once. For an existing ESPHome device, preserve its original key and hostname. Merge the names in [secrets.example.yaml](../secrets.example.yaml) into your local file. Give each meter its own credentials and name. The encrypted API and native OTA use the API key. Keep binaries and logs private.

The [configuration](../energy-pm.yaml), [local component](../components/energy_meter/) and partition CSV must stay together. For a test build with disposable credentials, run `./tests/build.sh`. This removes the temporary project and binaries on exit.

On a compatible unit running this firmware, use **Energy-PM-Setup** and the setup password if Wi-Fi is not yet configured. Add the device in Home Assistant under **Settings → Devices & services → ESPHome** using its hostname or IP address, port 6053 and the API key. No Home Assistant automation is required. The driver owns GPIO6 (TX) and GPIO7 (RX) exclusively.

## Energy and calibration

- **Active power** is signed. **Energy** is an absolute kWh counter with Home Assistant state class `total_increasing`. Reverse flow adds to energy. Avoid using it for net grid import or separate export accounting.
- The first valid BL0942 counter reading after ESP restart establishes zero. The accumulator lives in RAM. Home Assistant can keep long-term statistics across observed resets. Readings around restarts or disconnections can be lost. There is no flash-backed billing total.
- The driver applies 24-bit modular subtraction to consecutive CF_CNT values. It rejects intervals longer than five minutes and deltas above a 6 kW plausibility envelope plus two counts of tolerance. This internal check does not define the hardware rating. Each rejection increments **Counter discontinuities** and establishes a fresh baseline.
- **Apparent power** equals RMS voltage times RMS current. **Power factor** is the magnitude of active power divided by apparent power, in percent. It is unavailable below 1 VA and above a ratio of 1.02. Small overshoots are capped at 100%.
- Treat the default references as initial estimates. Compare against a suitable independent meter under stable loads. Adjust each divisor using `new_reference = old_reference × indicated_value / reference_value`. Use voltage for `voltage_reference` and current for `current_reference`. Never divide by zero. The power and energy divisors are derived from those values. Recheck signed power and accumulated energy separately.
- The meter reports about every second. If no valid full packet arrives for 3.5 seconds, the driver marks readings unavailable and probes the chip again. FAST and waveform rates count valid register replies. Their peaks cover the interval since the last packet.

## First physical test

1. Confirm **Meter online**, plausible frequency and voltage, both read rates above zero and stable UART error counts after startup.
2. Record idle and steady-load values. Compare voltage, current, active power and power factor to the independent meter. For a stable 100 W load over ten minutes, expect about 0.0167 kWh. Compare energy differences over the same time interval.
3. Collect several [triggered traces](analysis.md) and check their timing and coverage. Evaluate profiles using fresh starts that were excluded from the library.
4. Check that the Energy dashboard tracks an increasing total and that restarting the ESP introduces no artificial jump. Retain the reference readings and firmware revision with your own results.

## Sources

- [ESPHome board notes](https://devices.esphome.io/devices/shelly-pm-mini-gen3/), [BL0942 documentation](https://esphome.io/components/sensor/bl0942/) and [Belling BL0942 data sheet](https://www.belling.com.cn/media/file_object/bel_product/BL0942/datasheet/BL0942_V1.1_en.pdf), especially the mode bits, RMS equations, waveform and UART protocol.
- [Home Assistant sensor state classes](https://developers.home-assistant.io/docs/core/entity/sensor/) and [individual device energy tracking](https://www.home-assistant.io/docs/energy/individual-devices/).
- The UART transport and hardware configuration are adapted from the author's earlier PM Mini Gen3 ESPHome driver, revision `2098073`.
- Partition CSV adapted from [Free-Shelly OTA, revision defb52f](https://github.com/oxynatOr/free-shelly-ota/blob/defb52f42d51f6bea783a187071a99aefc6ee581/partitions/MiniPMG3-stock-2.2.0.csv). Flags come from the original Shelly 2.2.0 package. See [license](../third-party/free-shelly-ota/LICENSE) and [notice](../third-party/free-shelly-ota/NOTICE).
