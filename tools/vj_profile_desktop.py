"""Profile GVFJ08 rev 0 on the active Windows display using the desktop controller path."""
import argparse
import csv
import itertools
import json
import os
from pathlib import Path
import struct
import subprocess
import time
import zlib

from vj_verify_desktop_av import analyze_movie, close_window


def stage_recording(path, arena=False, stone_platforms=False):
    frames = [(0, 0)] * (6600 if stone_platforms else 5000)
    for start, stop, buttons, x in (
        (175, 340, 0x1000, 0), (350, 690, 0x100, 0), (1000, 2000, 0x10, 0),
        (2000, 2400, 0x100, 120), (2400, 2660, 4, 0), (2660, 2930, 8, 0),
        (2930, 3150, 0x10, 0), (3150, 4800, 0x200, 110),
    ):
        for i in range(start, stop):
            frames[i] = (buttons if (i - start) % 40 < 8 else 0, x)
    if arena or stone_platforms:
        # Use paired jump inputs past the first soldier, then turn inside the pink-crate arena.
        for i in range(3150, len(frames)):
            jump = (i - 3150) % 65
            frames[i] = (0x100 if jump < 4 or 20 <= jump < 24 else 0, 120)
        for i in range(3540, len(frames)):
            x = -116 if (i - 3540) % 320 < 150 else 116
            attack = i % 14
            frames[i] = (0x400 if attack < 5 else 0x200 if 8 <= attack < 11 else 0, x)
    if stone_platforms:
        # Clear the pink-crate encounter, cross the pit and climb the stone steps.
        for i in range(4620, 5350):
            phase = (i - 4620) % 52
            frames[i] = (0x200 if phase < 12 or 19 <= phase < 33 else 0, 120)
        for i in range(5350, 5820):
            phase = (i - 5350) % 72
            buttons = 0x100 if phase < 24 or 32 <= phase < 45 else 0
            if (i // 18) % 3 == 0:
                buttons |= 0x800
            frames[i] = (buttons, 120)
        # Drop from the upper platform and fight beneath it.
        for i in range(5820, len(frames)):
            buttons = 0
            if i >= 5970:
                buttons = 0x100 if i % 72 < 12 else 0x800 if i % 19 < 7 else 0
            frames[i] = (buttons, -120 if i < 5950 else 120)
    runs = [(len(list(group)), *frame) for frame, group in itertools.groupby(frames)]
    payload = b"".join(struct.pack("<HHbbbbBB", n, buttons, x, 0, 0, 0, 0, 0) for n, buttons, x in runs)
    header = struct.pack("<IH6sQIIII", 0x564A544D, 1, b"GVFJ08", 0, len(frames), len(runs), 0, zlib.crc32(payload))
    path.write_bytes(header + payload)


def latest_field(trace):
    if not trace.exists():
        return 0
    with trace.open("rb") as f:
        size = f.seek(0, 2)
        if size < 1024:
            return 0
        f.seek(-1024, 2)
        return int(f.read().split(b"\n")[-2].split(b",")[0])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("part", choices=("movie", "stage", "uncapped", "arena", "arena-paced", "arena4"))
    parser.add_argument("--exe", type=Path, default=Path("build/generated_aot/Release/vj_port.exe"))
    parser.add_argument("--iso", type=Path, default=Path("ViewtifulJoe_Revival.iso"))
    parser.add_argument("--out", type=Path, required=True, help="A fresh directory for this run")
    parser.add_argument("--recording", type=Path, help="Replay an existing Stage 1 controller recording")
    parser.add_argument("--window", nargs=2, type=int, metavar=("FIRST", "LAST"), help="Inclusive VI endpoints")
    args = parser.parse_args()
    if args.window and (args.window[0] < 0 or args.window[1] <= args.window[0]):
        parser.error("the measurement window must have increasing nonnegative endpoints")
    if args.part == "movie" and (args.recording or args.window):
        parser.error("controller recordings and custom VI windows apply to Stage 1")
    out, exe, iso = args.out.resolve(), args.exe.resolve(), args.iso.resolve()
    out.mkdir(parents=True, exist_ok=False)
    root = Path(__file__).resolve().parents[1]
    cwd = root
    fields, audio = out / "fields.csv", out / "audio.csv"
    env = dict(os.environ, VJ_PERF_TRACE="1", VJ_PERF_FIELDS=str(fields),
               VJ_PERF_PRESENTS=str(out / "presents.csv"), VJ_AUDIO_TRACE=str(audio))
    env.pop("VJ_PERF_DTM", None)
    if args.part == "movie":
        env["VJ_WINMM_PCM"] = str(out / "winmm.pcm")
    if args.part != "movie":
        dtm = out / "stage1.dtm"
        if args.recording:
            dtm.write_bytes(args.recording.read_bytes())
        else:
            stage_recording(dtm, arena=args.part in ("arena", "arena-paced"), stone_platforms=args.part == "arena4")
        env["VJ_PERF_DTM"] = str(dtm)
    if args.part in ("uncapped", "arena", "arena4"):
        cwd = out
        (cwd / "config").mkdir()
        template = json.loads((root / "config/game_settings.template.json").read_text(encoding="utf-8"))
        template.update(vsync=False, limit_fps_60=False)
        (cwd / "config/game_settings.json").write_text(json.dumps(template), encoding="utf-8")
    default_window = (3630, 4530)
    if args.part in ("arena", "arena-paced"):
        default_window = (3720, 3870)
    elif args.part == "arena4":
        default_window = (6330, 6480)
    first_vi, last_vi = args.window or default_window
    end_field = 4990 if args.part == "movie" else last_vi + 30
    with (out / "console.txt").open("w") as log:
        proc = subprocess.Popen([str(exe), "--iso", str(iso), "--desktop-playable", "--log-dir", str(out)],
                                cwd=cwd, stdout=log, stderr=subprocess.STDOUT, env=env)
        try:
            deadline = time.monotonic() + 190
            while latest_field(fields) < end_field:
                if proc.poll() is not None or time.monotonic() >= deadline:
                    raise RuntimeError(f"Desktop playback stopped before VI {end_field}. Check {out}")
                time.sleep(0.4)
        finally:
            if proc.poll() is None:
                close_window(proc.pid)
                try:
                    proc.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    proc.terminate()
                    proc.wait(timeout=10)
                    raise
    if proc.returncode:
        return proc.returncode
    if args.part == "movie":
        report = analyze_movie(iso, audio, out, 360)
        (out / "movie.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
        return int(not report["pass"])
    with fields.open(newline="") as stream:
        stage = [r for r in csv.DictReader(stream) if first_vi <= int(r["vi"]) <= last_vi]
    count = last_vi - first_vi
    if len(stage) != count + 1:
        raise RuntimeError("Incomplete Stage 1 measurement window")
    first, last = stage[0], stage[-1]
    def delta(key):
        return int(last[key]) - int(first[key])
    seconds = delta("wall_us") / 1e6
    route_ok = all(int(r["title"]) == 0x06060000 and float(r["fovy"]) > 0 for r in stage)
    report = dict(first_vi=first_vi, last_vi=last_vi, stage1=route_ok, vi_per_second=count / seconds,
                  gx_submissions=delta("gx_frames"), completed_presents=delta("presented"),
                  underruns=delta("underruns"), full_ring_drops=delta("drops"))
    (out / "stage.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    return int(not route_ok or report["gx_submissions"] != count)


if __name__ == "__main__":
    raise SystemExit(main())
