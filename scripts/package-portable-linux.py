"""Package the Linux portable launcher. Run from the project root after
cmake -S . -B build-portable -DLONDON_PORTABLE=ON && cmake --build build-portable.
The package contains no game files: the player selects a clean Japanese BIN or CHD on
first launch and both editions are built locally into recompdata/runtime-v3."""
from hashlib import sha256
from pathlib import Path
import argparse
import json
import shutil
import sys
import tarfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tools.publish_coverage import validate_package

parser = argparse.ArgumentParser()
parser.add_argument("--build", type=Path, default=Path("build-portable"))
parser.add_argument("--zig", type=Path, help="Optional Linux Zig directory containing zig, LICENSE, README.md and lib")
args = parser.parse_args()
build = args.build
portable = build / "portable"
exe = portable / "LondonRecompiled"
if not exe.is_file():
    raise SystemExit(f"Missing {exe}. Build with -DLONDON_PORTABLE=ON first.")
out_dir = build / "London-Recompiled-v0.4.1-Linux-x64"
out_tar = out_dir.parent / (out_dir.name + ".tar.gz")
if out_dir.exists():
    shutil.rmtree(out_dir)
out_dir.mkdir(parents=True)
files = {}

def add(src, name=None):
    src = Path(src)
    name = name or src.as_posix()
    if (src.is_symlink() or not src.is_file() or name in files
            or ".." in Path(name).parts or Path(name).is_absolute()):
        raise ValueError(src)
    lower = src.name.lower()
    if (src.suffix.lower() in {".bin", ".chd", ".cue", ".iso", ".xdelta", ".zip", ".tar", ".gz",
                               ".lstr", ".so", ".dll", ".exe"}
            or lower in {"program.inc", "disc.json", "complete"}
            or src.name.startswith("libprogram")):
        raise ValueError(src)
    files[name] = src

add(exe, "LondonRecompiled")
for lang in "pt-BR en-US es-ES fr-FR de-DE it-IT ja-JP ko-KR zh-CN zh-TW".split():
    add("locales/" + lang + ".json")
for file in sorted(Path("translations/pt-BR").rglob("*.json")):
    add(file)
pt_lines_file = Path("translations/pt-BR/lines.json")
pt_lines = json.loads(pt_lines_file.read_bytes()) if pt_lines_file.is_file() else {}
if pt_lines:
    if "translations/pt-BR/coverage.json" not in files:
        raise SystemExit("Missing pt-BR coverage data: translations/pt-BR/coverage.json")
    coverage = validate_package(json.loads(Path("translations/pt-BR/coverage.json").read_bytes()))
    print("pt-BR coverage:", coverage["overall_text"]["translated_ids"], "/",
          coverage["overall_text"]["ids"], f"({coverage['overall_text']['percent']}%)")
for path in ["cpu/program.cpp", "cpu/state.hpp", "gpu/commands.inc", "gpu/mdec.inc",
             "gpu/panorama.inc", "spu/mixer.inc", "gte/transform.inc"]:
    add("src/runtime/" + path)
for name in ["CREDITS.md", "JSON-LICENSE.txt", "LICENSE"]:
    add(name)
add("docs/LINUX.md", "README.md")
add("docs/MUSIC.md", "MUSIC.md")
add("docs/guide/guide.json")
for lang in "pt-BR en-US es-ES fr-FR de-DE it-IT ja-JP ko-KR zh-CN zh-TW".split():
    add("docs/guide/locales/" + lang + ".json")
for folder in ["SDL3", "imgui"]:
    add(Path("vendor") / folder / "LICENSE.txt", "vendor/" + folder + "/LICENSE.txt")
if args.zig:
    zig = args.zig
    for name in ["zig", "LICENSE", "README.md"]:
        add(zig / name, "tools/zig/" + name)
    for file in sorted((zig / "lib").rglob("*")):
        if file.is_file():
            if file.suffix.lower() in {".exe", ".dll", ".pyc"}:
                raise ValueError(file)
            add(file, "tools/zig/" + file.relative_to(zig).as_posix())
for name, path in files.items():
    target = out_dir / name
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(path, target)
for target in out_dir.rglob("*"):
    if target.is_dir():
        continue
    if (target.suffix.lower() in {".bin", ".chd", ".cue", ".iso", ".xdelta", ".lstr", ".so", ".dll", ".exe"}
            or target.name in {"program.inc", "disc.json"}):
        raise ValueError(target)
if (out_dir / "generated").exists() or (out_dir / "recompdata").exists():
    raise ValueError("Package contains generated game data")
tmp = out_tar.with_suffix(".tar.gz.partial")
with tarfile.open(tmp, "w:gz") as archive:
    archive.add(out_dir, arcname=out_dir.name)
with tarfile.open(tmp) as archive:
    names = {member.name for member in archive.getmembers() if member.isfile()}
    expected = {out_dir.name + "/" + name for name in files}
    if names != expected:
        raise ValueError("Archive verification failed")
tmp.replace(out_tar)
print(out_dir)
print(out_tar, len(files), sha256(out_tar.read_bytes()).hexdigest())
