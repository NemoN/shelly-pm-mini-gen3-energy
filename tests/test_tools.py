"""Round-trip the real driver's output through the host-side tools."""
from contextlib import redirect_stderr, redirect_stdout
import io
from pathlib import Path
import sys
import xml.etree.ElementTree as ET

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import meter

log = Path(sys.argv[1])
lines = ["[11:23:02]\033[0;32m[I][energy_meter:041]: " + line + "\033[0m\n"
         for line in log.read_text().splitlines()]
dest = log.parent / "export"
with redirect_stdout(io.StringIO()):
    complete = []
    for line in lines:
        complete.append(line)
        if "TRACE_END" in line:
            break
    assert meter.record(complete, dest) == (1, 0)
live, = dest.glob("*-meter.csv")
assert len(live.read_text().splitlines()) > 10
trace, = dest.glob("*-trace*.csv")
rows = meter.read_trace(trace)
assert rows[0][0] < -250000 and rows[-1][0] >= 3000000
features = meter.signature(rows)
assert features["start_peak"] > 7000 and features["running_median"] == 2000
meter.plot(rows, trace.with_suffix(".svg"))
assert ET.parse(trace.with_suffix(".svg")).getroot().tag.endswith("svg")
with redirect_stdout(io.StringIO()), redirect_stderr(io.StringIO()):
    broken = list(complete)
    broken.pop(next(i for i, line in enumerate(broken) if "TRACE_DATA" in line))
    assert meter.record(broken, dest / "broken") == (0, 1)
    assert meter.record(complete[:-1], dest / "short") == (0, 1)
assert len(list(dest.glob("*-trace*.csv"))) == 1
library = dest / "library"


def reference(label, scale):
    folder = library / label
    folder.mkdir(parents=True)
    for n, multiplier in enumerate((0.99, 1, 1.01)):
        with (folder / f"{n}.csv").open("w") as out:
            print(meter.HEADER, file=out)
            for t, c, v in rows:
                print(f"{t},{c},{int(v*scale*multiplier)}", file=out)


reference("motor", 1)
reference("lamp", 0.3)
assert meter.compare(features, library)["match"] == "motor"
assert meter.compare({k: v*3 for k, v in features.items()}, library)["match"] == "unknown"
reference("other_motor", 1.02)
assert meter.compare(features, library)["match"] == "unknown"
print("PASS log to CSV, missing chunks, SVG, profile matching, ambiguous and unknown loads")

# Compare both modes on the same simulated UART and clock.
burst = []
for line in lines[len(complete):]:
    burst.append(line)
    if "TRACE_END" in line:
        break
with redirect_stdout(io.StringIO()):
    assert meter.record(burst, dest / "wave") == (1, 0)
wave, = (dest / "wave").glob("*-trace*.csv")
samples = meter.read_trace(wave)
assert all(c == "W" and t >= 0 for t, c, _ in samples)
assert samples[-1][0] >= 3000000
normal_rate = sum(0 <= t < 3000000 and c == "W" for t, c, _ in rows) / 3
burst_rate = sum(t < 3000000 for t, _, _ in samples) / 3
assert burst_rate > normal_rate * 1.10
print(f"PASS simulated waveform reads/s: {normal_rate:.1f} mixed, {burst_rate:.1f} burst")
