"""Compare captured opening PCM to an independent signed 16-bit stereo disc decode."""
from __future__ import annotations

import argparse
import json
from pathlib import Path

import numpy as np

from vj_verify_desktop_av import read_trace


def compare(trace: Path, reference: Path, source_rate: int) -> dict:
    data, blocks = read_trace(trace)
    transfers = np.diff(data["dma_frames"], prepend=0)
    active = np.flatnonzero(transfers > 0)
    if not len(active):
        raise ValueError("Capture contains no movie DMA")
    first = int(active[0])
    stops = np.flatnonzero(transfers[first:] == 0)
    if not len(stops):
        raise ValueError("Capture ends before the movie releases its DMA channel")
    stop = first + int(stops[0])
    captured = blocks[first:stop].reshape(-1, 2).astype(np.int32)
    source = np.fromfile(reference, dtype="<i2").reshape(-1, 2)
    mixed_frames = len(captured) * 2 // 3
    # Sample endpoints on the two clocks. Two zero guard frames model the
    # empty stereo delay line before the first decoded source sample.
    pos, rem = np.divmod(np.arange(1, mixed_frames + 1, dtype=np.int64) * source_rate, 32000)
    if pos[-1] > len(source):
        raise ValueError("Independent source recording is shorter than the DMA interval")
    padded = np.pad(source, ((2, 0), (0, 0))).astype(float)
    frac = rem[:, None] / 32000
    at_32k = padded[pos] * (1 - frac) + padded[pos + 1] * frac
    # The desktop preset applies the AX soft limiter before output resampling.
    knee = 0.84139514 * 32768
    headroom = 0.995 * 32768 - knee
    magnitude = np.abs(at_32k)
    limited = np.sign(at_32k) * (knee + headroom * np.tanh((magnitude - knee) / headroom))
    at_32k = np.pad(np.rint(np.where(magnitude > knee, limited, at_32k)), ((1, 1), (0, 0)), mode="edge")
    at_32k[0] = 0
    pos, rem = np.divmod(np.arange(1, len(captured) + 1, dtype=np.int64) * 2, 3)
    frac = rem[:, None] / 3
    expected = np.rint(at_32k[pos] * (1 - frac) + at_32k[pos + 1] * frac).astype(np.int32)
    residual = captured - expected
    audible = np.flatnonzero(captured.any(axis=1))
    if not len(audible):
        raise ValueError("Captured movie is entirely silent")
    silence = ~captured[audible[0]:audible[-1] + 1].any(axis=1)
    edges = np.flatnonzero(np.diff(np.r_[False, silence, False])).reshape(-1, 2)
    consumed = int(transfers[first:stop].sum())
    report = dict(stereo_frames=len(captured), max_sample_error_lsb=int(np.abs(residual).max()),
                  max_step_error_lsb=int(np.abs(np.diff(residual, axis=0)).max()),
                  interior_gaps_over_2ms=int(np.sum(edges[:, 1] - edges[:, 0] > 96)),
                  source_tail_frames=len(source) - consumed,
                  audible_unplayed_source_frames=int(np.count_nonzero(source[consumed:].any(axis=1))))
    report["passed"] = (report["max_sample_error_lsb"] <= 1 and report["max_step_error_lsb"] <= 1
                        and report["interior_gaps_over_2ms"] == 0 and report["audible_unplayed_source_frames"] == 0
                        and consumed == mixed_frames * source_rate // 32000)
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", type=Path, help="Audio CSV with its adjacent .pcm capture")
    parser.add_argument("reference", type=Path, help="Independently decoded HVQM4 stereo PCM, little-endian s16")
    parser.add_argument("--source-rate", type=int, default=32028, help="Rate in the movie's H4M header")
    args = parser.parse_args()
    if args.source_rate <= 0:
        parser.error("--source-rate must be positive")
    result = compare(args.trace, args.reference, args.source_rate)
    print(json.dumps(result, indent=2))
    raise SystemExit(int(not result["passed"]))
