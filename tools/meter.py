#!/usr/bin/env python3
"""Read ESPHome logs, export CSV and compare current signatures offline."""
import argparse
import csv
from datetime import datetime, timezone
import json
import math
from pathlib import Path
import re
from statistics import median
import sys

ANSI = re.compile(r"\x1b\[[0-9;]*m")
HEADER = "offset_us,channel,raw"
METER = ("received_utc,uptime_ms,voltage_v,current_a,active_w,apparent_va,pf_pct,"
         "frequency_hz,energy_kwh,fast_peak,wave_peak,uart_errors,counter_gaps")


def utc():
    return datetime.now(timezone.utc)


def validate(rows):
    if not rows or len(rows) > 2304:
        raise ValueError("Invalid trace length")
    last = rows[0][0]
    for t, channel, value in rows:
        if t < last or channel not in ("F", "W"):
            raise ValueError("Invalid time order or channel")
        if channel == "F" and not 0 <= value < 2**24:
            raise ValueError("Invalid FAST value")
        if channel == "W" and not -(2**19) <= value < 2**19:
            raise ValueError("Invalid WAVE value")
        last = t


def parse_row(row):
    t, channel, value = row.split(",")
    return int(t), channel, int(value)


def record(lines, directory):
    directory.mkdir(parents=True, exist_ok=True)
    prefix = utc().strftime("%Y%m%dT%H%M%S%fZ")
    live = directory / (prefix + "-meter.csv")
    active = None
    saved = rejected = 0
    for line in lines:
        msg = ANSI.sub("", line).strip()
        if "METER_CSV " in msg:
            values = msg.split("METER_CSV ", 1)[1].split(",")
            if len(values) != 12:
                continue
            try:
                fields = [float(v) for v in values]
            except ValueError:
                continue
            if not all(math.isfinite(v) or math.isnan(v) for v in fields):
                continue
            if not live.exists():
                live.write_text(METER + "\n")
                print(live, flush=True)
            with live.open("a", newline="") as out:
                csv.writer(out).writerow([utc().isoformat(), *fields])
            continue
        match = re.search(r"TRACE_(BEGIN|DATA|END)\s+(.+)$", msg)
        if not match:
            continue
        kind, payload = match.groups()
        try:
            seq, *parts = payload.split()
            if kind == "BEGIN":
                if active is not None:
                    rejected += 1
                    print("Discarding unfinished trace", file=sys.stderr)
                size, before = map(int, parts)
                if not 0 <= before < size <= 2304:
                    raise ValueError("Invalid header")
                active, rows = seq, []
            elif active is None:
                continue
            elif seq != active:
                raise ValueError("Transfer changed")
            elif kind == "DATA":
                if not parts or int(parts[0]) != len(rows) or len(parts) > 9:
                    raise ValueError("Missing or repeated chunk")
                rows.extend(map(parse_row, parts[1:]))
                if len(rows) > size:
                    raise ValueError("Excess samples")
            else:
                validate(rows)
                if len(rows) != size or sum(t < 0 for t, _, _ in rows) != before:
                    raise ValueError("Incomplete trace")
                saved += 1
                path = directory / f"{prefix}-trace-{saved:03}.csv"
                with path.open("x", newline="") as out:
                    out.write(HEADER + "\n")
                    csv.writer(out).writerows(rows)
                print(path, flush=True)
                active = None
        except ValueError as exc:
            print(f"{exc}. Use Replay capture.", file=sys.stderr)
            active = None
            rejected += 1
    if active is not None:
        print("Incomplete transfer. Use Replay capture.", file=sys.stderr)
        rejected += 1
    return saved, rejected


def read_trace(path):
    with path.open() as f:
        if f.readline().strip() != HEADER:
            raise ValueError(f"{path} is not a trace")
        rows = [parse_row(line.strip()) for line in f]
    validate(rows)
    return rows


def signature(rows):
    """Use raw current features from comparable, threshold-triggered starts."""
    fast = [(t, v) for t, c, v in rows if c == "F"]
    wave = [v for t, c, v in rows if c == "W" and 1500000 <= t < 3000000]
    idle = [v for t, v in fast if t < 0]
    startup = [v for t, v in fast if 0 <= t < 500000]
    steady = [v for t, v in fast if 1500000 <= t < 3000000]
    if (len(idle) < 10 or len(startup) < 20 or len(steady) < 60 or len(wave) < 150
            or max(b[0] - a[0] for a, b in zip(fast, fast[1:])) > 80000):
        raise ValueError("Insufficient samples. Arm at idle and keep the load running for 3 s.")
    baseline = median(idle)
    run = median(steady) - baseline
    noise = median(abs(v - baseline) for v in idle)
    if run <= max(5, 6 * noise):
        raise ValueError("No clear sustained load above idle")
    return {
        "start_peak": max(startup) - baseline,
        "start_mean": sum(startup) / len(startup) - baseline,
        "running_median": run,
        "running_wave_rms": math.sqrt(sum(v * v for v in wave) / len(wave)),
    }


def compare(features, library):
    """One directory per label. Each label gets the median distance of its examples."""
    scores = []
    for group in sorted(library.iterdir()):
        if not group.is_dir():
            continue
        distances = []
        for example in sorted(group.glob("*.csv")):
            reference = signature(read_trace(example))
            diffs = [(features[k] - v) / max(1, abs(v), abs(features[k]))
                     for k, v in reference.items()]
            distances.append(math.sqrt(sum(x * x for x in diffs) / len(diffs)))
        if len(distances) >= 3:
            scores.append((median(distances), group.name))
    if not scores:
        raise ValueError("Provide at least three reference traces in each label directory")
    scores.sort()
    best, label = scores[0]
    if best > 0.20 or (len(scores) > 1 and scores[1][0] - best < 0.05):
        label = "unknown"
    return {"match": label, "distances": {name: round(d, 4) for d, name in scores}}


def plot(rows, path):
    """Draw the FAST envelope and a 60 ms current detail around the trigger."""
    svg = ['<svg xmlns="http://www.w3.org/2000/svg" width="960" height="540" viewBox="0 0 960 540">',
           '<rect width="100%" height="100%" fill="#102037"/>',
           '<g font-family="system-ui,sans-serif" fill="#eff6ff">',
           '<text x="34" y="46" font-size="24" font-weight="600">Current at startup</text>',
           '<text x="926" y="46" text-anchor="end" fill="#afc7df">Raw counts · time from trigger</text>']
    for channel, title, top, color in (("F", "FAST  /  envelope", 104, "#54dfc2"),
                                         ("W", "I_WAVE  /  sampled current", 342, "#ffbd6a")):
        data = [(t / 1000, v) for t, c, v in rows if c == channel
                and (channel == "F" or -10_000 <= t <= 50_000)]
        if len(data) < 2:
            raise ValueError("Too few samples to plot")
        start, end = min(0, data[0][0]), max(1, data[-1][0])
        lo = min(0, min(v for _, v in data))
        hi = max(1, max(v for _, v in data))
        def x(t):
            return 103 + (t - start) / (end - start) * 815
        def y(v):
            return top + (hi - v) / (hi - lo) * 142
        svg.append(f'<text x="34" y="{top-14}" fill="{color}" font-weight="600">{title}</text>')
        for v in sorted(set([lo, 0, hi])):
            svg.append(f'<path d="M103 {y(v)}h815" stroke="#39526c"/>')
            svg.append(f'<text x="93" y="{y(v)+4}" text-anchor="end" font-size="12">{v}</text>')
        for t in (start, (start+end)/2, end):
            svg.append(f'<text x="{x(t)}" y="{top+165}" text-anchor="middle" font-size="12">{t:.1f} ms</text>')
        svg.append(f'<path d="M{x(0)} {top}v142" stroke="white" stroke-dasharray="4 5"/>')
        points = " ".join(f"{x(t):.1f},{y(v):.1f}" for t, v in data)
        svg.append(f'<polyline points="{points}" fill="none" stroke="{color}" stroke-width="2"/>')
        if channel == "W":
            svg.extend(f'<circle cx="{x(t)}" cy="{y(v)}" r="3" fill="{color}"/>' for t, v in data)
    path.write_text("\n".join(svg + ["</g></svg>"]), encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="action", required=True)
    sub.add_parser("record").add_argument("directory", type=Path)
    analyze = sub.add_parser("analyze")
    analyze.add_argument("trace", type=Path)
    analyze.add_argument("--library", type=Path)
    graph = sub.add_parser("plot")
    graph.add_argument("trace", type=Path)
    args = parser.parse_args()
    if args.action == "record":
        _, rejected = record(sys.stdin, args.directory)
        return int(bool(rejected))
    rows = read_trace(args.trace)
    if args.action == "plot":
        output = args.trace.with_suffix(".svg")
        plot(rows, output)
        print(output)
        return 0
    result = {"features": signature(rows)}
    if args.library:
        result.update(compare(result["features"], args.library))
    print(json.dumps(result, indent=2))
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        sys.exit(130)
    except (OSError, ValueError) as error:
        sys.exit(str(error))
