"""Package Windows Easy Setup. Run from the project root after a portable MSVC build.

The package never contains game files. The Brazilian Portuguese translation is
unreviewed: by default the script refuses to bundle non-empty translations and
requires the explicit --allow-experimental-translation flag (used by the GitHub
Actions Windows workflow) to ship translations/pt-BR from the checkout.
"""
from hashlib import sha256
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED
import argparse
import json
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tools.publish_coverage import validate_package

parser = argparse.ArgumentParser()
parser.add_argument("--build", type=Path, default=Path("build-portable"))
parser.add_argument("--zig", type=Path, required=True,
                    help="Extracted official Zig 0.13.0 Windows directory (zig.exe, LICENSE, README.md, lib/)")
parser.add_argument("--allow-experimental-translation", action="store_true",
                    help="Bundle the unreviewed pt-BR translation files from translations/pt-BR as experimental")
args = parser.parse_args()
build, zig = args.build, args.zig
out = build / "London-Recompiled-v0.4.1-Windows-x64.zip"
tmp = out.with_suffix(".zip.partial")
files = {}

def add(src, name=None):
    src = Path(src)
    name = name or src.as_posix()
    if (src.is_symlink() or not src.is_file() or name in files
            or ".." in Path(name).parts or Path(name).is_absolute()
            or src.suffix.lower() in {".bin", ".chd", ".cue", ".iso", ".xdelta", ".zip", ".lstr",
                                      ".seq", ".vab", ".psf"}
            or src.name == "program.inc"):
        raise ValueError(src)
    files[name] = src

for name in ["LondonRecompiled.exe", "SDL3.dll"]:
    if not (build / name).is_file():
        raise SystemExit(f"Missing {build / name}. Build with -DLONDON_PORTABLE=ON first.")
    add(build / name, name)
add("recomplauncher.json")
add("LICENSE")
add("PORTABLE.md", "README.md")
for name in ["CREDITS.md", "JSON-LICENSE.txt"]:
    add(name)
add("docs/MUSIC.md", "MUSIC.md")
add("docs/guide/guide.json")
for lang in "pt-BR en-US es-ES fr-FR de-DE it-IT ja-JP ko-KR zh-CN zh-TW".split():
    add("docs/guide/locales/" + lang + ".json")
add(Path("vendor/picosha2.h"), "vendor/picosha2.h")
for folder, target in [("imgui", "imgui"), ("SDL3", "SDL3")]:
    add(Path("vendor") / folder / "LICENSE.txt", "vendor/" + target + "/LICENSE.txt")
for lang in "pt-BR en-US es-ES fr-FR de-DE it-IT ja-JP ko-KR zh-CN zh-TW".split():
    add("locales/" + lang + ".json")

# Review gate: the public package stays English/Japanese unless the caller
# explicitly opts into the experimental translation. The whole translations
# folder is bundled because the pt-BR manifest requires its codec and chapters.
pt_dir = Path("translations/pt-BR")
lines = json.loads((pt_dir / "lines.json").read_bytes())
if not isinstance(lines, dict):
    raise ValueError("translations/pt-BR/lines.json must be a JSON object")
if lines and not args.allow_experimental_translation:
    raise ValueError("Public translations require separate review; "
                     "pass --allow-experimental-translation to bundle them as experimental")
for file in sorted(pt_dir.rglob("*.json")):
    add(file, file.as_posix())
if lines:
    if "translations/pt-BR/coverage.json" not in files:
        raise ValueError("Missing pt-BR coverage data: translations/pt-BR/coverage.json")
    coverage = validate_package(json.loads((pt_dir / "coverage.json").read_bytes()))
    print("pt-BR coverage:", coverage["overall_text"]["translated_ids"], "/",
          coverage["overall_text"]["ids"], f"({coverage['overall_text']['percent']}%)")
manifest = json.loads((pt_dir / "manifest.json").read_bytes())
for chapter in manifest.get("chapters", []):
    rel = "translations/pt-BR/" + chapter["file"]
    if rel not in files:
        raise ValueError("Missing pt-BR chapter: " + rel)
for key in ("glyphs", "ligatures", "widths"):
    rel = "translations/pt-BR/" + manifest["codec"][key]
    if rel not in files:
        raise ValueError("Missing pt-BR codec file: " + rel)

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
        raise ValueError("SHA-256 mismatch: " + name)
with ZipFile(tmp, "w", ZIP_DEFLATED, compresslevel=3) as archive:
    for name, path in files.items():
        archive.write(path, name)
with ZipFile(tmp) as archive:
    if archive.testzip() or set(archive.namelist()) != set(files):
        raise ValueError("Archive verification failed")
    for name in archive.namelist():
        lower = name.lower()
        if ("music-v1" in Path(lower).parts
                or Path(lower).suffix in {".seq", ".vab", ".psf", ".chd", ".bin", ".cue", ".iso"}
                or "recompdata" in Path(lower).parts
                or Path(lower).name in {"disc.json", "complete", "original.iso", "original.bin"}):
            raise ValueError("Music/game data in package: " + name)
tmp.replace(out)
print(out, len(files), sha256(out.read_bytes()).hexdigest())
print(f"translations/pt-BR: {len(lines)} lines, "
      + ("experimental package included" if lines else "empty lines, package metadata only"))
