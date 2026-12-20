"""Package Windows Easy Setup. Run from the project root after a portable MSVC build."""
from hashlib import sha256
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED
import json

import argparse
parser = argparse.ArgumentParser()
parser.add_argument("--build", type=Path, default=Path("build-portable"))
parser.add_argument("--zig", type=Path, required=True)
args = parser.parse_args()
build, zig = args.build, args.zig
out = build / "London-Recompiled-v0.2-Windows-x64.zip"
tmp = out.with_suffix(".zip.partial")
files = {}

def add(src, name=None):
    src = Path(src)
    name = name or src.as_posix()
    if (src.is_symlink() or not src.is_file() or name in files
            or ".." in Path(name).parts or Path(name).is_absolute()
            or src.suffix.lower() in {".bin", ".cue", ".iso", ".xdelta", ".zip", ".lstr"}
            or src.name == "program.inc"):
        raise ValueError(src)
    files[name] = src

for name in ["LondonRecompiled.exe", "SDL3.dll"]:
    add(build / name, name)
add("recomplauncher.json")
add("LICENSE")
add("PORTABLE.md", "README.md")
for name in ["CREDITS.md", "JSON-LICENSE.txt"]:
    add(name)
add(Path("vendor/picosha2.h"), "vendor/picosha2.h")
for folder, target in [("imgui", "imgui"), ("SDL3", "SDL3")]:
    add(Path("vendor") / folder / "LICENSE.txt", "vendor/" + target + "/LICENSE.txt")
for lang in "pt-BR en-US es-ES fr-FR de-DE it-IT ja-JP ko-KR zh-CN zh-TW".split():
    add("locales/" + lang + ".json")
if json.loads(Path("translations/pt-BR/lines.json").read_bytes()) != {}:
    raise ValueError("Public translations require separate review")
for name in ["lines.json", "manifest.json"]:
    add("translations/pt-BR/" + name, "translations/pt-BR/" + name)
for path in ["cpu/program.cpp", "cpu/state.hpp", "gpu/commands.inc", "gpu/mdec.inc",
             "gpu/panorama.inc", "spu/mixer.inc", "gte/transform.inc"]:
    add("src/runtime/" + path)
for name in ["zig.exe", "LICENSE", "README.md"]:
    add(zig / name, "tools/zig/" + name)
for file in sorted((zig / "lib").rglob("*")):
    if file.is_file():
        if file.suffix.lower() in {".exe", ".dll", ".pyc"}:
            raise ValueError(file)
        add(file, "tools/zig/" + file.relative_to(zig).as_posix())
for name, digest in {
    "tools/zig/zig.exe": "2e44af5bbf7a72ef8cbdae370284687c95d65a19affa469d2ad0364d905b8e84",
    "SDL3.dll": "55f17c87b32e07ef46365d604131c063014e4e47ce58da9ec061720ddfb90d82",
}.items():
    if sha256(files[name].read_bytes()).hexdigest() != digest:
        raise ValueError(name)
with ZipFile(tmp, "w", ZIP_DEFLATED, compresslevel=3) as archive:
    for name, path in files.items():
        archive.write(path, name)
with ZipFile(tmp) as archive:
    if archive.testzip() or set(archive.namelist()) != set(files):
        raise ValueError("Archive verification failed")
tmp.replace(out)
print(out, len(files), sha256(out.read_bytes()).hexdigest())
