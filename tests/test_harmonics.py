"""Check the real driver export, independent signals and rejection criteria."""
from pathlib import Path
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from harmonics import ORDERS, analyze
from meter import read_trace

rows = read_trace(Path(sys.argv[1]))


def check(trace, expected_hz, target, tolerance):
    result = analyze(trace)
    assert abs(result["fundamental_hz"] - expected_hz) < 0.005, result
    found = [result["harmonics"][f"H{k}"]["percent_of_fundamental"] for k in ORDERS]
    assert np.max(np.abs(np.array(found) - target)) < tolerance, result
    print(f"PASS {expected_hz} Hz, H3/5/7/9 (%) {found}")


def reject(trace):
    try:
        analyze(trace)
    except ValueError:
        return
    raise AssertionError("Invalid trace passed")


check(rows, 49.97, [20, 10, 7, 4], 0.1)
rng = np.random.default_rng(42)
times = np.array([t for t, _, _ in rows])
# Model register age, modest UART timestamp error and additive noise.
seconds = (times + rng.uniform(-64, 64, len(times)) + rng.normal(0, 15, len(times))) / 1e6
phase = 2 * np.pi * 50.03 * seconds
wave = (np.sin(phase) - 0.27 * np.cos(3*phase) + 0.11 * np.sin(5*phase)
        + 0.03 * np.cos(7*phase) + 0.08 * np.sin(9*phase)
        + 0.02 * np.sin(2*phase) + 0.04 * np.cos(11*phase) + rng.normal(0, 0.01, len(times)))
check([(t, "W", int(v * 4000)) for t, v in zip(times, wave)], 50.03, [27, 11, 3, 8], 0.6)
check([(t, "W", int(np.sin(a) * 4000)) for t, a in zip(times, phase)], 50.03, [0]*4, 0.5)
reject(rows[:900])
reject(rows[:500] + rows[550:])
reject([(t, "W", 0) for t, _, _ in rows])
reject([(t, "W", v * (2 if t > 1000000 else 1)) for t, _, v in rows])
reject([(t, "W", int(4000 * np.sin(2*np.pi*50*t/1e6))) for t in range(0, 3000001, 2000)])
reject([(t, "W", int(rng.normal(0, 1000))) for t, _, _ in rows])
reject([(0, "F", 42)] + rows)
print("PASS rejects gaps, weak signals, load changes, synchronous aliasing, noise and mixed traces")

# Sweep idealized UART timings independently of the driver's 250 us test loop.
# The simulated register holds a value for 128 us. Its age is unknown to the fit.
errors = []
for interval in (1600, 1625, 1630, 1640, 1645, 1650, 1653, 1655, 1660, 1667,
                 1670, 1680, 1700, 1750, 1800, 1900, 1987, 2000, 2100):
    intervals = np.full(2000, interval)
    steps = np.arange(1, len(intervals) + 1) % 200
    intervals[(steps >= 100) & (steps % 5 == 4)] += 191
    t = np.r_[0, np.cumsum(intervals)]
    t = t[:np.searchsorted(t, 3000000) + 1]
    a = 2*np.pi*50*((t + 540)//128*128) / 1e6
    v = 30000 * (np.sin(a) + 0.30*np.sin(3*a) + 0.15*np.cos(5*a)
                 + 0.04*np.sin(7*a) + 0.10*np.cos(9*a))
    result = analyze([(x, "W", int(value)) for x, value in zip(t, v)])
    found = [result["harmonics"][f"H{k}"]["percent_of_fundamental"] for k in ORDERS]
    errors.append(np.max(np.abs(np.array(found) - [30, 15, 4, 10])))
assert max(errors) < 0.5
print(f"PASS {len(errors)} simulated cadences, worst absolute error {max(errors):.2f} pp")
