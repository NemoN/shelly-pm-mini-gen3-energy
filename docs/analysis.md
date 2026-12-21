# Capture and compare starts

Use the [log reader](../README.md#record-a-start) on a computer that can reach the ESPHome API. Both streams share that encrypted connection. Keep the CSV files private because they can reveal household activity. Store them under the ignored `captures/` directory.

## Recordings

- **Log meter readings** enables one CSV record per valid meter packet. The logger writes a timestamped `*-meter.csv` with host UTC receipt time, device uptime, electrical readings, raw peaks and cumulative diagnostic counts. A gap in the stream remains a gap. Device uptime wraps after roughly 49.7 days.
- **Arm next start** waits for FAST below the selected level followed by a sample at or above it. Set the level before arming. Allow at least a second of idle time. **Waiting for load** turns off at the trigger. Keep the load running for at least three seconds.
- **Capture now** starts at the command, even if the load is already running. Use this for plots. For comparisons use threshold-triggered starts with comparable idle conditions.
- **Capture available** indicates a complete recording in RAM. Transfer starts automatically after collection. Wait about 10–12 seconds for the filename before starting another capture. The logger rejects missing chunks. **Replay capture** sends the last trace again, including after a missed connection. Replays produce new files, so exclude duplicates from training.
- **Cancel capture** clears the buffer, including a stored recording. A new accepted capture or restart also replaces it. The recorded data never goes to device flash. A meter disconnect aborts a pending or active recording.

The trace CSV has columns `offset_us,channel,raw`. Negative times precede the trigger. Timestamps mark receipt of a valid UART reply. **F** is the unsigned I_FAST_RMS half-cycle indicator. **W** is the signed 20-bit I_WAVE sample. Sampling is irregular. The driver also reads a full packet approximately once per second. Inspect actual time gaps before interpreting peaks.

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
