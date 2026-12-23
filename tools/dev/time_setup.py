#!/usr/bin/env python3
"""Time the portable first-run preparation phase by phase.

Runs ``LondonRecompiled --prepare`` into a fresh data directory and prints the
wall-clock time of each stage from its progress lines. Put ``english.xdelta``
beside the executable (or have network access for the download) and pass a
clean Japanese SLPS-01787 BIN or CHD.

Usage:
  python3 tools/dev/time_setup.py --exe build-portable/portable/LondonRecompiled \
      --game "/path/Japan.bin" --data /tmp/london-timing
"""
from __future__ import annotations

import argparse
import os
import subprocess
import sys
import time
from pathlib import Path

MARKERS = [
    ("disc_done", lambda line: "progress 0.10 Checking English patch" in line),
    ("patch_done", lambda line: "progress 0.18 Preparing Japanese game" in line),
    ("jp_done", lambda line: "generated/program.inc" in line and "english/program.inc" not in line),
    ("en_done", lambda line: "english/program.inc" in line),
    ("compile_start", lambda line: "Compiling Japanese and English modules" in line),
    ("compile_done", lambda line: "progress 0.97 Extracting music" in line),
    ("ready", lambda line: line.startswith("progress 1 Ready")),
]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, required=True)
    parser.add_argument("--game", type=Path, required=True)
    parser.add_argument("--data", type=Path, required=True, help="Fresh, empty data directory")
    args = parser.parse_args()

    exe = args.exe.resolve()
    data = args.data.resolve()
    if data.exists() and any(data.iterdir()):
        raise SystemExit(f"Data directory is not fresh and empty: {data}")
    data.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ)
    env["RECOMPLAUNCHER_DATA"] = str(data)
    started = time.monotonic()
    proc = subprocess.Popen(
        [str(exe), "--prepare", "--game", str(args.game.resolve()), "--data", str(data)],
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, bufsize=1, env=env,
    )
    times: dict[str, float] = {}
    for line in proc.stdout:
        now = time.monotonic() - started
        text = line.rstrip("\n")
        print(f"{now:8.2f}  {text}", flush=True)
        for name, match in MARKERS:
            if name not in times and match(text):
                times[name] = now
    code = proc.wait()
    total = time.monotonic() - started
    print(f"rc={code} total={total:.2f}s", flush=True)

    def span(a: str, b: str) -> float | None:
        if a in times and b in times:
            return times[b] - times[a]
        return None

    rows = [
        ("check Japanese disc (BIN SHA-256)", times.get("disc_done")),
        ("check English patch", span("disc_done", "patch_done")),
        ("prepare Japanese", span("patch_done", "jp_done")),
        ("translate + prepare English", span("jp_done", "en_done")),
        ("compile both modules", span("compile_start", "compile_done")),
        ("music library", span("compile_done", "ready")),
    ]
    print()
    for label, value in rows:
        print(f"{label:34}: {'n/a' if value is None else f'{value:6.2f}s'}")
    print(f"{'total':34}: {total:6.2f}s")
    return code


if __name__ == "__main__":
    sys.exit(main())
