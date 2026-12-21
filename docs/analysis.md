# Capture and compare starts

Use the [log reader](../README.md#record-a-start) on a computer that can reach the ESPHome API. Both streams share that encrypted connection. Keep the CSV files private because they can reveal household activity. Store them under the ignored `captures/` directory.

## Recordings

- **Log meter readings** enables one CSV record per valid meter packet. The logger writes a timestamped `*-meter.csv` with host UTC receipt time, device uptime, electrical readings, raw peaks and cumulative diagnostic counts. A gap in the stream remains a gap. Device uptime wraps after roughly 49.7 days.
- **Arm next start** waits for FAST below the selected level followed by a sample at or above it. Set the level before arming. Allow at least a second of idle time. **Waiting for load** turns off at the trigger. Keep the load running for at least three seconds.
- **Capture now** starts at the command, even if the load is already running. Use this for plots. For comparisons use threshold-triggered starts with comparable idle conditions.
- **Capture available** indicates a complete recording in RAM. Transfer starts automatically after collection. Wait about 10–12 seconds for the filename before starting another capture. The logger rejects missing chunks. **Replay capture** sends the last trace again, including after a missed connection. Replays produce new files, so exclude duplicates from training.
- **Cancel capture** clears the buffer, including a stored recording. A new accepted capture or restart also replaces it. The recorded data never goes to device flash. A meter disconnect aborts a pending or active recording.

The trace CSV has columns `offset_us,channel,raw`. Negative times precede the trigger. For mixed startup traces, timestamps mark receipt of a valid UART reply. The harmonic mode timestamps the request instead. **F** is the unsigned I_FAST_RMS half-cycle indicator. **W** is the signed 20-bit I_WAVE sample. Sampling is irregular. The driver also reads a full packet approximately once per second. Inspect actual time gaps before interpreting peaks.

## Plot and classify

For a working example without hardware, run `./tests/run.sh --demo` from the repository root.

```sh
python3 tools/meter.py plot captures/demo/start.csv
python3 tools/meter.py analyze captures/demo/start.csv
```

The SVG shows the FAST envelope and a detail of I_WAVE around the trigger. Dots mark individual waveform samples. Lines between them are visual guides. These samples cannot establish the true maximum between reads.

For a real comparison, create one folder per device under `captures/library/`. Place at least three independent trace CSV files in each. Use the same meter, trigger level and background load. Keep the test recording separate. For example, after naming your files as shown below, run the comparison from the repository root.

```text
captures/
  library/
    fan/
      01.csv
      02.csv
      03.csv
    drill/
      01.csv
      02.csv
      03.csv
  test.csv
```

```sh
python3 tools/meter.py analyze captures/test.csv --library captures/library
```

The [Python tool](../tools/meter.py) subtracts the idle FAST median from the first three features. It extracts the FAST peak and mean during the first 0.5 seconds, the FAST median from 1.5 to 3 seconds, and the RMS of sampled raw WAVE values in that same late interval. The last feature includes background current. The tool rejects traces with insufficient coverage or no clear sustained rise.

Each feature difference is divided by the greater absolute magnitude of the pair, with a floor of one count. The root mean square of the four normalized differences gives one distance per example. A label's score is its median distance. Lower is closer. A best score above 0.20 or a gap below 0.05 between the two best labels yields `unknown`. These cutoffs are experimental. Distances are not probabilities. Simultaneous loads, nearly identical appliances, variable speeds and changing backgrounds can cause false matches. Classification runs on the computer only.

## Periodic current harmonics

Select **Capture harmonics** with the log reader connected and the appliance running at a constant setting. The button clears the previous capture, skips any outstanding reply, and collects only signed I_WAVE samples for three seconds. The usual one-second meter packets continue. The firmware resumes FAST reads automatically. Allow time for the transfer, then run the following command using the actual CSV path.

```sh
uv run tools/harmonics.py captures/demo/harmonics.csv
```

The [estimator](../tools/harmonics.py) requires a dedicated capture. The example uses simulated data from `./tests/run.sh --demo`. Ordinary startup traces work with `tools/meter.py analyze` and `plot` as before. Use unmodified captures and only the stated 50 Hz hardware configuration.

### Why timing matters

At 38,400 baud each transaction uses 60 wire bits, giving a combined ceiling of 640 reads per second. A conventional uniformly sampled spectrum reaching 450 Hz would require more than 900 samples per second and suitable filtering. Here, observations from different cycles can constrain a periodic model if they fall at sufficiently different phases. See the [Tektronix equivalent-time overview](https://www.tek.com/vn/documents/application-note/real-time-versus-equivalent-time-sampling) and [SciPy notes on uneven sampling](https://docs.scipy.org/doc/scipy/reference/generated/scipy.signal.lombscargle.html).

The firmware alternates blocks of 100 back-to-back reads and 100 reads with a 191 µs pause every fifth request. This reduces the risk of always sampling the same phases. The timestamp precedes the UART write. A constant sampling delay changes phase, but variations in register age, serial latency and scheduling can distort the measured amplitudes. The timestamp cannot establish the exact conversion time.

### Interpretation

The tool independently estimates the fundamental near 50 Hz in each of three one-second windows. It fits a DC offset plus sine and cosine terms at integer multiples up to order 19 to reduce interference from other orders. It reports the median of each H3, H5, H7 and H9 amplitude divided by the fundamental amplitude, expressed as a percentage. At 50 Hz these correspond to 150, 250, 350 and 450 Hz.

- `wave_reads_per_s` is the mean observed read rate. `above_half_mean_rate` flags a component at or above half this rate. Treat these estimates with particular caution.
- `spread_pp` is the range across windows in percentage points. `max_relative_rms_residual` is the largest residual RMS divided by the window's AC RMS. Neither value bounds the measurement error.
- The tool rejects poorly conditioned fits, clipping, insufficient signal, large gaps, large residuals and inconsistent windows. Unmodeled tones, harmonics or correlated timing errors can still mimic a convincing result. A low residual does not rule out aliasing.
- Use only for comparing stable loads. This method cannot recover a broadband spectrum, power quality, phase angle or total harmonic distortion. It cannot reconstruct fast changes during startup.

### Checks before use

Run `./tests/run.sh --harmonics` with [uv](https://docs.astral.sh/uv/) installed. The host UART simulation produced 472.7 I_WAVE reads/s in mixed mode and 561.7 in the dedicated capture. These are simulation results. The [signal tests](../tests/test_harmonics.py) include known harmonics, frequency offsets, noise, timing uncertainty, degenerate phase coverage and a sweep of 19 synthetic read intervals.

For hardware validation, compare repeated steady-state captures to an independent reference instrument. Check H3 and H5 first, then H7 and H9. Record the observed rate, rejected traces and differences per order. A successful build alone provides no hardware accuracy guarantee.
