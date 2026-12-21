"""Check a trusted, unpacked Linux release launcher before publishing it."""
import argparse
import os
import re
import subprocess
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("launcher", type=Path)
exe = parser.parse_args().launcher.resolve(strict=True)
limit = (2, 35)
os.environ["LC_ALL"] = "C"

# Match version requirements, not GLIBCXX or the host's own glibc version.
info = subprocess.check_output(["readelf", "--wide", "--version-info", exe], text=True)
versions = re.findall(r"\bName:\s+GLIBC_(\d+(?:\.\d+)+)\b", info)
if not versions:
    raise SystemExit("No GLIBC requirements found in the launcher")
highest = max(tuple(map(int, version.split("."))) for version in versions)
print("Highest required GLIBC:", ".".join(map(str, highest)), flush=True)
if highest > limit:
    raise SystemExit("Linux release exceeds GLIBC_" + ".".join(map(str, limit)))

# ldd may exit successfully even when a library is missing.
libs = subprocess.run(["ldd", exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
print(libs.stdout, end="")
if libs.returncode or "not found" in libs.stdout:
    raise SystemExit("Unresolved launcher dependencies")
if "libSDL3.so" in libs.stdout:
    raise SystemExit("The release launcher must include SDL3 statically")
