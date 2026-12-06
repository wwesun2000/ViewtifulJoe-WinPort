"""Measure real desktop WinMM playback and replay the Stage 1 route on GVFJ08 rev 0."""
from __future__ import annotations

import argparse
import csv
import ctypes
from ctypes import wintypes
import json
import os
from pathlib import Path
import subprocess
import time

import numpy as np

from vj_eff_text_probe import parse_fst_entries
from vj_mcp_regression import McpStdioClient
from vj_v12_vwatch_unlock_driver import vj_v12_boot, vj_v12_enter_stage1, vj_v12_step
from vj_v13_vulkan_vwatch_driver import vj_v13_capture_rgb


def close_window(pid: int) -> bool:
    user = ctypes.windll.user32
    found = False

    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def visit(hwnd, _):
        nonlocal found
        owner = wintypes.DWORD()
        user.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        name = ctypes.create_unicode_buffer(128)
        if owner.value == pid and user.GetClassNameW(hwnd, name, len(name)) and name.value == "VJ_Vulkan_WndClass":
            found = bool(user.PostMessageW(hwnd, 0x10, 0, 0))
            return False
        return True

    user.EnumWindows(visit, 0)
    return found


def read_trace(path: Path):
    with path.open(encoding="ascii", newline="") as stream:
        rows = list(csv.DictReader(stream))
    if not rows:
        raise RuntimeError("The runtime produced no audio subframes")
    pcm = np.fromfile(str(path) + ".pcm", dtype="<i2")
    if len(pcm) != len(rows) * 480:
        raise RuntimeError("Incomplete 48 kHz stereo trace")
    return {k: np.array([int(r[k]) for r in rows]) for k in rows[0]}, pcm.reshape(-1, 480)


def levels(samples):
    silent = (samples == 0).all(axis=1)
    identical = (samples[1:] == samples[:-1]).all(axis=1) & ~silent[1:]
    stereo = samples[1:].reshape(-1, 240, 2)
    has_ac = (stereo != stereo[:, :1, :]).any(axis=(1, 2))
    return {
        "repeated_adjacent_ac_subframes": int((identical & has_ac).sum()),
        "subframes": len(samples),
        "peak_s16": int(np.max(np.abs(samples.astype(np.int32)))),
        "rms_s16": round(float(np.sqrt(np.mean(samples.astype(float) ** 2))), 2),
        "silent_subframes": int(silent.sum()),
        "repeated_adjacent_nonzero_subframes": int(identical.sum()),
    }


def movie(exe, iso, out, fields, record_seconds):
    trace = out / "movie_audio.csv"
    desktop = out / "desktop"
    desktop.mkdir(exist_ok=True)
    args = [str(exe), "--desktop-playable", "--backend", "vulkan", "--aspect", "16:9", "--scale", "2",
            "--iso", str(iso), "--log-dir", str(desktop)]
    with (desktop / "console.log").open("w") as log:
        with subprocess.Popen(args, cwd=desktop, stdout=log, stderr=subprocess.STDOUT,
                              env={**os.environ, "VJ_AUDIO_TRACE": str(trace)}) as proc:
            try:
                proc.wait(timeout=record_seconds)
                raise RuntimeError(f"Desktop runtime exited early ({proc.returncode})")
            except subprocess.TimeoutExpired:
                try:
                    if not close_window(proc.pid) or proc.wait(timeout=15):
                        raise RuntimeError("Desktop runtime failed to close cleanly")
                finally:
                    if proc.poll() is None:
                        proc.terminate()
                        proc.wait(timeout=10)

    return analyze_movie(iso, trace, desktop, fields)


def analyze_movie(iso, trace, desktop, fields):
    with iso.open("rb") as disc:
        game_id, entries = parse_fst_entries(disc)
        entry = next(e for e in entries if e["path"] == "/movie/title.h4m")
        disc.seek(entry["offset"])
        header = disc.read(0x44)
    if not header.startswith(b"HVQM4"):
        raise RuntimeError("Opening track has no HVQM4 header")
    data, pcm = read_trace(trace)
    delta = np.diff(data["dma_frames"], prepend=0)
    audible = np.flatnonzero((delta > 0) & (pcm != 0).any(axis=1))
    if not len(audible):
        raise RuntimeError("No audible movie DMA reached the mixer")
    start = int(audible[0])
    first = int(data["vi"][start])
    end = int(np.searchsorted(data["vi"], first + fields))
    if end >= len(pcm):
        raise RuntimeError(f"Only {int(data['vi'][-1]) - first} movie fields captured")
    movie_rate = int.from_bytes(header[0x40:0x44], "big")
    # The source phase starts at the first latched DMA block. Keep the integer
    # carry so a lost sample cannot be hidden by another 161-frame block.
    dma_start = int(np.flatnonzero(delta > 0)[0])
    count = np.arange(len(delta) - dma_start + 1, dtype=np.int64)
    expected_dma = np.diff(count * movie_rate // 200)
    bad_dma = np.zeros(len(delta), dtype=bool)
    bad_dma[dma_start:] = delta[dma_start:] != expected_dma
    sl = slice(start, end)
    result = levels(pcm[sl])
    result.update(first_vi=first, last_vi=int(data["vi"][end - 1]), fields=fields,
                  guest_rates_hz=np.unique(data["rate"][sl]).tolist(),
                  output_hz=48000, starts=int(data["starts"][end - 1]),
                  active_ax_voices=int(data["voices"][sl].max()),
                  dma_frames_missing=int(bad_dma[sl].sum()),
                  underruns=int(data["underruns"][end-1] - data["underruns"][start-1]),
                  drops=int(data["drops"][end-1] - data["drops"][start-1]),
                  winmm_frames=int(data["submitted"][end-1] - data["submitted"][start-1]),
                  last_recorded_vi=int(data["vi"][-1]), total_recording_underruns=int(data["underruns"][-1]))
    result["track_seen"] = "/movie/title.h4m" in (desktop / "vj_runtime.log").read_text(encoding="utf-8", errors="replace")
    # One physical write for each four mixer blocks. Check spacing as well as
    # length so a dropped packet cannot pass through a long interval of zeros.
    submitted = np.diff(data["submitted"], prepend=0)
    writes = np.flatnonzero(submitted)
    if not len(writes):
        raise RuntimeError("No WinMM writes in desktop trace")
    due = (np.arange(len(submitted)) - writes[0]) % 4 == 0
    invalid_write = (due != (submitted > 0)) | (due & ((submitted < 960) | (submitted > 980)))
    result["invalid_winmm_writes"] = int(invalid_write[sl].sum())
    result["pass"] = (result["track_seen"] and result["starts"] == 1 and result["rms_s16"] > 0
                      and result["invalid_winmm_writes"] == 0
                      and not any(result[k] for k in ("silent_subframes", "dma_frames_missing", "drops", "underruns",
                                                     "repeated_adjacent_nonzero_subframes")))
    stops = np.flatnonzero(delta[start:] == 0)
    stop = start + int(stops[0]) if len(stops) else len(pcm)
    empty_queues = np.flatnonzero(np.diff(data["underruns"], prepend=0)[start:stop])
    result["first_underrun_vi"] = int(data["vi"][start + empty_queues[0]]) if len(empty_queues) else None
    window_pass = bool(result["pass"])
    result["window_pass"] = window_pass
    full = levels(pcm[start:stop])
    audible_rows = np.flatnonzero((pcm[start:stop] != 0).any(axis=1))
    last_audible = start + int(audible_rows[-1]) + 1
    full["terminal_silent_subframes"] = stop - last_audible
    full["silent_subframes_before_last_audible"] = full["silent_subframes"] - (stop - last_audible)
    picture_count = int.from_bytes(header[0x1c:0x20], "big")
    us_per_picture = int.from_bytes(header[0x24:0x28], "big")
    full.update(first_vi=first, last_vi=int(data["vi"][stop-1]),
                invalid_winmm_writes=int(invalid_write[start:stop].sum()),
                winmm_frames=int(submitted[start:stop].sum()),
                movie_seconds=picture_count * us_per_picture / 1e6,
                captured_seconds=(stop-start)/200,
                underruns=int(data["underruns"][stop-1] - data["underruns"][start-1]),
                drops=int(data["drops"][stop-1] - data["drops"][start-1]),
                winmm_starts=int(data["starts"][stop-1]),
                descriptors_written=int(data["writes"][stop-1] - data["writes"][start-1]),
                descriptors_latched=int(data["latches"][stop-1] - data["latches"][start-1]),
                missing_dma_subframes=int(bad_dma[start:stop-1].sum()))
    full["complete"] = bool(len(stops)) and abs(full["captured_seconds"] - full["movie_seconds"]) < 0.5
    result.update(game_id=game_id, header_sample_rate=int.from_bytes(header[0x40:0x44], "big"),
                  opening=full)
    result["pass"] = (window_pass and full["complete"] and full["underruns"] == 0 and full["drops"] == 0
                      and full["missing_dma_subframes"] == 0 and full["invalid_winmm_writes"] == 0
                      and full["winmm_starts"] == 1
                      and full["repeated_adjacent_ac_subframes"] == 0 and full["silent_subframes_before_last_audible"] == 0)
    return result


def stage(exe, iso, out, aspect="16:9"):
    trace = out / "stage_audio.csv"
    path = out / "stage"
    path.mkdir(exist_ok=True)
    previous_trace = os.environ.get("VJ_AUDIO_TRACE")
    os.environ["VJ_AUDIO_TRACE"] = str(trace)
    marks = {}
    with_context = Path.cwd()
    try:
        os.chdir(path)
        client = McpStdioClient(exe, ["--windowed", "--backend", "vulkan", "--aspect", aspect,
                                     "--lang", "zh-CN", "--scale", "2", "--log-dir", str(path)])
        try:
            vj_v12_boot(client, iso)
            vj_v12_step(client, 12, 300000)

            def mark(label):
                marks[label] = client.call_tool("audio_diag")["mixed_frames"]
                if label == "forest_street":
                    vj_v13_capture_rgb(client, path / "forest_street.png")

            vj_v12_enter_stage1(client, mark)
            if not all(p in marks for p in ("title_screen", "stage1_theater", "forest_street", "combat_hud")):
                raise RuntimeError(f"Stage 1 route stopped at {list(marks)}")
            for i in range(4):
                vj_v12_step(client, 1, 2000000)
                target = out / "stage1_no_43_seam.png" if i == 0 else path / f"next_{i}.png"
                vj_v13_capture_rgb(client, target)
            mark("end")
        finally:
            client.close()
    finally:
        os.chdir(with_context)
        if previous_trace is None:
            os.environ.pop("VJ_AUDIO_TRACE", None)
        else:
            os.environ["VJ_AUDIO_TRACE"] = previous_trace
    data, pcm = read_trace(trace)
    start, end = marks["title_screen"], marks["end"]
    report = levels(pcm[start:end])
    report.update(marks=marks, first_vi=int(data["vi"][start]), last_vi=int(data["vi"][end-1]),
                  dma_frames_after_title=int(data["dma_frames"][end-1] - data["dma_frames"][start-1]),
                  max_ax_voices=int(data["voices"][start:end].max()))
    report["feedback_seen"] = "Fullscreen feedback viewport" in (path / "vj_runtime.log").read_text(encoding="utf-8", errors="replace")
    report["pass"] = (report["feedback_seen"] and report["dma_frames_after_title"] == 0 and report["max_ax_voices"] > 0
                      and report["repeated_adjacent_ac_subframes"] == 0 and report["rms_s16"] > 0)
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, default=Path("build/generated_aot/Release/vj_port.exe"))
    parser.add_argument("--iso", type=Path, default=Path("ViewtifulJoe_Revival.iso"))
    parser.add_argument("--out", type=Path, default=Path("build/fix_verify"))
    parser.add_argument("--stage-aspect", choices=("16:9", "21:9"), default="16:9")
    parser.add_argument("--movie-fields", type=int, default=360)
    parser.add_argument("--record-seconds", type=float, default=110)
    parser.add_argument("--part", choices=("movie", "stage", "both"), default="both")
    args = parser.parse_args()
    exe, iso, out = args.exe.resolve(), args.iso.resolve(), args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    results = {}
    if args.part in ("movie", "both"):
        results["movie"] = movie(exe, iso, out, args.movie_fields, args.record_seconds)
    if args.part in ("stage", "both"):
        results["stage"] = stage(exe, iso, out, args.stage_aspect)
    report = json.dumps(results, indent=2)
    (out / f"verification_{args.part}.json").write_text(report + "\n", encoding="utf-8")
    print(report)
    return int(not all(r["pass"] for r in results.values()))


if __name__ == "__main__":
    raise SystemExit(main())
