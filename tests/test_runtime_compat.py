"""Compatibility and upgrade-path tests for the portable launcher runtime.

Builds small stub modules (legacy v0.3/v0.4-style, current API 2, newer API,
wrong layout, missing core export) and checks the real launcher binary's
``--runtime-check`` and ``--migrate-runtime`` commands. The same script runs in
the Linux and Windows GitHub Actions workflows, so an accidental new required
module export or a broken migration fails CI.

Usage: python3 tests/test_runtime_compat.py --exe /path/to/LondonRecompiled
"""
from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FIXTURE = ROOT / "tests" / "fixtures" / "runtime_stub.cpp"
WINDOWS = os.name == "nt"
LAYOUT = 3676196
COMPLETE_FILES = [
    "complete",
    "original.iso",
    "generated/english/disc.iso",
    "generated/disc.json",
    "generated/english/disc.json",
    "generated/c70ea26073b099d11469ef49ce88538d687e97ddaf8f8abd11627acd3fc1812d.exe",
    "generated/english/f7825e61bccd8218f838ef6f15a15d95386bb04a50dc1468fc2c692b2b7b72a4.exe",
]


def module_names():
    return ("program.dll", "program_en.dll") if WINDOWS else ("libprogram.so", "libprogram_en.so")


def compile_stub(build_dir: Path, name: str, defines: dict[str, str], compiler: str) -> Path:
    source = build_dir / (name.replace(".", "_") + ".cpp")
    shutil.copyfile(FIXTURE, source)
    out = build_dir / name
    if WINDOWS and out.suffix.lower() != ".dll":
        out = out.with_suffix(".dll")
    if WINDOWS and Path(compiler).name.lower() in {"cl", "cl.exe"}:
        args = [compiler, "/nologo", "/LD", "/EHsc", "/std:c++20", str(source), f"/Fe:{out}"]
        args += [f"/D{k}={v}" if v is not None else f"/D{k}" for k, v in defines.items()]
    else:
        args = [compiler, "-shared", "-fPIC", "-O0", "-std=c++20", "-o", str(out), str(source)]
        args += [f"-D{k}={v}" if v is not None else f"-D{k}" for k, v in defines.items()]
    completed = subprocess.run(args, cwd=build_dir, text=True, capture_output=True)
    if completed.returncode != 0 or not out.is_file():
        raise SystemExit(f"Could not compile fixture {name}:\n{completed.stdout}\n{completed.stderr}")
    return out


def make_runtime(data: Path, module: Path):
    runtime = data / "runtime-v3"
    if runtime.exists():
        shutil.rmtree(runtime)
    (runtime / "generated" / "english").mkdir(parents=True)
    for rel in COMPLETE_FILES:
        (runtime / rel).write_bytes(b"1")
    for name in module_names():
        shutil.copyfile(module, runtime / name)


def run(exe: Path, *args: str):
    env = dict(os.environ)
    env.setdefault("SDL_VIDEODRIVER", "dummy")
    env.setdefault("SDL_AUDIODRIVER", "dummy")
    return subprocess.run([str(exe), *args], text=True, capture_output=True, env=env, timeout=60)


def check(exe: Path, data: Path, expected_state: str, expected_code: int, extra: str = ""):
    completed = run(exe, "--runtime-check", "--data", str(data))
    if completed.returncode != expected_code:
        raise SystemExit(
            f"--runtime-check expected exit {expected_code}, got {completed.returncode}\n"
            f"stdout: {completed.stdout}\nstderr: {completed.stderr}"
        )
    try:
        doc = json.loads(completed.stdout)
    except json.JSONDecodeError as exc:
        raise SystemExit(f"--runtime-check did not print JSON: {completed.stdout!r} ({exc})")
    if doc.get("state") != expected_state:
        raise SystemExit(f"expected state {expected_state}, got {doc}")
    if extra and extra not in (doc.get("reason") or ""):
        raise SystemExit(f"expected {extra!r} in reason, got {doc}")
    print(f"PASS --runtime-check {expected_state} (exit {expected_code})")
    return doc


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--exe", type=Path, required=True)
    parser.add_argument("--compiler", default=os.environ.get("CXX") or os.environ.get("CC") or "c++")
    args = parser.parse_args()
    exe = args.exe.resolve()
    if not exe.is_file():
        raise SystemExit(f"Launcher not found: {exe}")
    if WINDOWS and Path(args.compiler).name.lower() not in {"cl", "cl.exe"}:
        args.compiler = "cl"

    with tempfile.TemporaryDirectory(prefix="london-runtime-compat-") as tmp:
        tmp = Path(tmp)
        build = tmp / "build"
        build.mkdir()
        legacy = compile_stub(build, "legacy_module", {"FIXTURE_LEGACY": None}, args.compiler)
        current = compile_stub(build, "current_module", {"FIXTURE_API": "2"}, args.compiler)
        future = compile_stub(build, "future_module", {"FIXTURE_API": "99"}, args.compiler)
        layout = compile_stub(build, "layout_module", {"FIXTURE_LAYOUT": "123"}, args.compiler)
        missing = compile_stub(
            build, "missing_module", {"FIXTURE_MISSING_EXECUTE": None}, args.compiler
        )

        data = tmp / "data"
        data.mkdir()

        # No runtime yet: normal first run.
        doc = check(exe, data, "missing", 2)
        if doc.get("usable"):
            raise SystemExit(f"missing runtime reported as usable: {doc}")

        make_runtime(data, current)
        doc = check(exe, data, "compatible", 0)
        if doc.get("apiVersion") != 2 or doc.get("legacy"):
            raise SystemExit(f"current module not detected correctly: {doc}")

        # v0.3/v0.4 modules had no module_api_version and no take_game_events.
        # They must keep working as legacy API 1 instead of blocking startup.
        make_runtime(data, legacy)
        doc = check(exe, data, "legacy", 0)
        if doc.get("apiVersion") != 1 or not doc.get("legacy"):
            raise SystemExit(f"legacy module not detected correctly: {doc}")

        # Incompatible modules are detected before starting.
        make_runtime(data, future)
        check(exe, data, "incompatible", 2, "module API 99")
        make_runtime(data, layout)
        check(exe, data, "incompatible", 2, "incompatible machine layout")
        make_runtime(data, missing)
        check(exe, data, "incompatible", 2, "missing required runtime exports")

        # Incomplete runtime is also offered for migration.
        runtime = data / "runtime-v3"
        shutil.rmtree(runtime)
        runtime.mkdir()
        (runtime / "complete").write_text("1")
        check(exe, data, "incomplete", 2, "incomplete")

        # Upgrade path: migration removes only runtime-v3 and preserves
        # profile, saves, settings and the music library.
        profile = data / "profile"
        (profile / "autosave").mkdir(parents=True)
        (profile / "launcher.json").write_text('{"schema":3,"language":"pt-BR"}')
        (profile / "autosave" / "quick.lstr").write_bytes(b"save-data")
        music = data / "music-v1"
        music.mkdir()
        (music / "manifest.json").write_text('{"tracks":[]}')
        make_runtime(data, future)
        before_profile = (profile / "launcher.json").read_bytes()
        before_save = (profile / "autosave" / "quick.lstr").read_bytes()
        before_music = (music / "manifest.json").read_bytes()
        migrated = run(exe, "--migrate-runtime", "--data", str(data))
        if migrated.returncode != 0 or "removed incompatible runtime-v3" not in migrated.stdout:
            raise SystemExit(f"--migrate-runtime failed:\n{migrated.stdout}\n{migrated.stderr}")
        if (data / "runtime-v3").exists():
            raise SystemExit("--migrate-runtime did not remove incompatible runtime-v3")
        if (profile / "launcher.json").read_bytes() != before_profile:
            raise SystemExit("profile/launcher.json changed during migration")
        if (profile / "autosave" / "quick.lstr").read_bytes() != before_save:
            raise SystemExit("save file changed during migration")
        if (music / "manifest.json").read_bytes() != before_music:
            raise SystemExit("music library changed during migration")
        check(exe, data, "missing", 2)
        print("PASS --migrate-runtime removes only incompatible runtime-v3 and keeps profile/saves/music")

        # A failed prepare with an invalid disc must not delete the old runtime
        # before the new disc has been validated.
        bad_disc = tmp / "not-a-disc.bin"
        bad_disc.write_bytes(b"not a PlayStation disc")
        make_runtime(data, future)
        failed = run(exe, "--prepare", "--game", str(bad_disc), "--data", str(data))
        if failed.returncode == 0:
            raise SystemExit("invalid disc was unexpectedly accepted")
        if not (data / "runtime-v3" / "libprogram.so").exists() and not (data / "runtime-v3" / "program.dll").exists():
            raise SystemExit("invalid disc deleted the existing runtime before validation")
        print("PASS failed --prepare keeps the old runtime when the new disc is invalid")

        # Migration is a no-op for a usable runtime.
        make_runtime(data, current)
        again = run(exe, "--migrate-runtime", "--data", str(data))
        if again.returncode != 0 or "nothing to do" not in again.stdout or not (data / "runtime-v3").is_dir():
            raise SystemExit(f"--migrate-runtime touched a compatible runtime:\n{again.stdout}")
        print("PASS --migrate-runtime leaves a compatible runtime untouched")

    print("PASS runtime compatibility and upgrade checks")
    return 0


if __name__ == "__main__":
    sys.exit(main())
