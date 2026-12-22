"""Compile the native runtime module from an extracted portable package.

The launchers build src/runtime/cpu/program.cpp on first run with the bundled
Zig (on Windows: ``tools/zig/zig.exe c++ -target x86_64-windows-gnu ...``).
That compile only sees the files shipped inside the package, so a header or
include that exists in the checkout but was left out of the ZIP breaks setup
for every Windows user.

This test reproduces that compile from the packaged sources with a minimal
generated program.inc fixture for both editions. Run it against the extracted
Windows ZIP (with the packaged zig.exe) and, on Linux, cross-compile the Linux
package's sources for x86_64-windows-gnu with Zig 0.13 to catch regressions
before release.

Usage:
  python tests/test_module_compile.py --package <extracted-package> --zig <zig>
"""
from __future__ import annotations

import argparse
import os
import subprocess
import sys
import tempfile
from pathlib import Path

REQUIRED_RUNTIME = [
    "src/runtime/cpu/program.cpp",
    "src/runtime/cpu/state.hpp",
    "src/runtime/module_api.hpp",
    "src/runtime/gpu/commands.inc",
    "src/runtime/gpu/mdec.inc",
    "src/runtime/gpu/panorama.inc",
    "src/runtime/spu/mixer.inc",
    "src/runtime/gte/transform.inc",
]

FIXTURE = "int step(){return Missing;}\n"


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--package", type=Path, required=True,
                        help="Extracted package directory (contains src/runtime/)")
    parser.add_argument("--zig", type=Path, required=True,
                        help="Path to Zig 0.13 used by the launcher")
    parser.add_argument("--target", default="x86_64-windows-gnu",
                        help="Zig target triple for the module build")
    args = parser.parse_args()

    package = args.package.resolve()
    zig = args.zig.resolve()
    if not zig.is_file():
        raise SystemExit(f"Zig not found: {zig}")
    missing = [rel for rel in REQUIRED_RUNTIME if not (package / rel).is_file()]
    if missing:
        raise SystemExit("Missing runtime sources in package: " + ", ".join(missing))

    windows = "windows" in args.target or args.target == "native-os-windows"
    names = ("libprogram_en.so", "libprogram.so") if not windows else (
        "program_en.dll", "program.dll")
    source = package / "src/runtime/cpu/program.cpp"

    with tempfile.TemporaryDirectory(prefix="london-module-build-") as raw:
        tmp = Path(raw)
        env = dict(os.environ)
        env["ZIG_GLOBAL_CACHE_DIR"] = str(tmp / "zig-global")
        env["ZIG_LOCAL_CACHE_DIR"] = str(tmp / "zig-local")
        for english, output_name in ((False, names[1]), (True, names[0])):
            inc = tmp / "generated"
            if english:
                inc = inc / "english"
            inc.mkdir(parents=True, exist_ok=True)
            (inc / "program.inc").write_text(FIXTURE)
            output = tmp / output_name
            command = [
                str(zig), "c++", "-target", args.target, "-std=c++20", "-O1",
                "-shared", "-Wno-tautological-compare", "-I" + str(inc),
                str(source), "-o", str(output),
            ]
            if not windows:
                command[5:5] = ["-fPIC", "-fvisibility=hidden"]
            completed = subprocess.run(command, cwd=tmp, text=True,
                                       capture_output=True, env=env)
            if completed.returncode != 0 or not output.is_file() or not output.stat().st_size:
                sys.stderr.write(" ".join(command) + "\n")
                sys.stderr.write(completed.stdout)
                sys.stderr.write(completed.stderr)
                raise SystemExit(
                    f"Runtime module compile failed for {'English' if english else 'Japanese'} edition "
                    f"(exit {completed.returncode})")
            magic = output.read_bytes()[:2]
            expected = b"MZ" if windows else b"\x7fE"
            if magic != expected:
                raise SystemExit(f"Unexpected module format for {output_name}: {magic!r}")
            print(f"PASS compiled {output_name} from packaged sources ({args.target}, "
                  f"{output.stat().st_size} bytes)")
    print("PASS runtime module builds from package sources")
    return 0


if __name__ == "__main__":
    sys.exit(main())
