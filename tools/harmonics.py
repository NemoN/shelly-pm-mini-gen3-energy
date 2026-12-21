# /// script
# requires-python = ">=3.10"
# dependencies = ["numpy>=2,<3"]
# ///
"""Estimate periodic current components from a three-second I_WAVE capture."""
import argparse
import json
from pathlib import Path
import sys

import numpy as np

from meter import read_trace

ORDERS = (3, 5, 7, 9)


def fit(t, y, hz, count, *, check_phases=True):
    # Simultaneous regression keeps even and unreported orders in the model.
    phase = (2 * np.pi * hz) * np.outer(t, np.arange(1, count + 1))
    design = np.column_stack((np.ones(len(t)), np.sin(phase), np.cos(phase)))
    coeffs, _, rank, singular = np.linalg.lstsq(design, y, rcond=None)
    if check_phases and (rank != design.shape[1] or singular[0] > 6 * singular[-1]):
        raise ValueError("Insufficient independent phases. Repeat the capture.")
    amplitudes = np.hypot(coeffs[1:count+1], coeffs[count+1:])
    residual = np.linalg.norm(y - design @ coeffs) / np.linalg.norm(y - y.mean())
    return amplitudes, float(residual)


def analyze_second(t, y):
    if len(y) < 400 or np.max(np.diff(t)) > 0.025:
        raise ValueError("Too few readings or a gap longer than 25 ms.")
    if np.std(y) < 4 or np.max(np.abs(y)) >= 524287:
        raise ValueError("Current signal is too small or clipped.")
    # Search around the expected mains frequency using actual request times.
    # Refine the fundamental by minimizing joint residuals, not FFT bins.
    t = t - t.mean()
    hz = 50.0
    for step in (0.05, 0.005, 0.0005):
        candidates = hz + step * np.arange(-10, 11)
        hz = float(min(candidates, key=lambda f: fit(t, y, f, 9, check_phases=False)[1]))
    if abs(hz - 50) > 0.49:
        raise ValueError("No stable fundamental near 50 Hz.")
    amp, residual = fit(t, y, hz, 19)
    if residual > 0.15 or amp[0] < max(8, np.std(y) * 0.5):
        raise ValueError("Weak fundamental or too much unexplained signal.")
    return hz, amp[0], 100 * amp[np.array(ORDERS) - 1] / amp[0], residual


def analyze(rows):
    if not rows or any(c != "W" or t < 0 for t, c, _ in rows):
        raise ValueError("Use Capture harmonics with a steady load.")
    t = np.array([a for a, _, _ in rows]) / 1e6
    y = np.array([v for _, _, v in rows], dtype=float)
    if (t[0] > 0.025 or not 3 <= t[-1] < 3.025 or
            np.any(np.diff(t) <= 0) or np.max(np.diff(t)) > 0.025):
        raise ValueError("Expected a complete three-second capture without long gaps.")
    windows = []
    for second in range(3):
        take = (t >= second) & (t < second + 1)
        windows.append(analyze_second(t[take], y[take]))
    hz, a1, ratios, residuals = map(np.array, zip(*windows))
    if (np.ptp(hz) > 0.08 or np.ptp(a1) > 0.10 * np.median(a1)
            or np.max(np.ptp(ratios, axis=0)) > 3):
        raise ValueError("Frequency, current or harmonic ratios changed between windows.")
    rate = float((len(t) - 1) / (t[-1] - t[0]))
    f = float(np.median(hz))
    return {
        "method": "experimental periodic current fit",
        "wave_reads_per_s": round(float(rate), 1),
        "fundamental_hz": round(f, 3),
        "max_relative_rms_residual": round(float(max(residuals)), 4),
        "harmonics": {
            f"H{k}": {"hz": round(k * f, 2),
                      "percent_of_fundamental": round(float(np.median(ratios[:, i])), 2),
                      "spread_pp": round(float(np.ptp(ratios[:, i])), 2),
                      "above_half_mean_rate": k * f >= rate / 2}
            for i, k in enumerate(ORDERS)
        },
    }


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", type=Path)
    try:
        print(json.dumps(analyze(read_trace(parser.parse_args().trace)), indent=2))
    except (ValueError, OSError) as exc:
        sys.exit(str(exc))
