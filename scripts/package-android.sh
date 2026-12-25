#!/usr/bin/env bash
# Package the London launcher/runtime as a BYOS Android APK.
# The APK does not contain the game. Build the native libs first (see docs/ANDROID.md),
# then run this script with the generated private root from the PC build.
set -euo pipefail

ANDROID_HOME="${ANDROID_HOME:-$HOME/android-sdk}"
BUILD_ROOT="${BUILD_ROOT:-/tmp}"
DATA_ROOT="${DATA_ROOT:-$PWD/build-linux/private}"
OUT_DIR="${OUT_DIR:-$PWD/build-android}"
BUILD_DIR="${BUILD_DIR:-$PWD/build-android}"
ANDROID_JAR="$ANDROID_HOME/platforms/android-35/android.jar"
BUILD_TOOLS="$ANDROID_HOME/build-tools/35.0.0"
JDK_HOME="${JDK_HOME:-$HOME/tools/jdk}"
export JAVA_HOME="$JDK_HOME"
export PATH="$JDK_HOME/bin:$PATH"

for f in "$ANDROID_JAR" "$BUILD_TOOLS/d8" "$BUILD_TOOLS/aapt2" "$BUILD_TOOLS/zipalign" "$BUILD_TOOLS/apksigner" "$BUILD_TOOLS/core-lambda-stubs.jar"; do
  [[ -e "$f" ]] || { echo "missing: $f" >&2; exit 1; }
done

ARM64_BUILD="${ARM64_BUILD:-$BUILD_ROOT/london-android-arm64}"
X86_BUILD="${X86_BUILD:-$BUILD_ROOT/london-android-x86_64}"
for so in libmain.so libprogram.so libprogram_en.so _deps/sdl3-build/libSDL3.so; do
  [[ -f "$ARM64_BUILD/$so" || -f "$X86_BUILD/$so" ]] || true
done

mkdir -p "$OUT_DIR" "$BUILD_DIR/classes" "$BUILD_DIR/package" "$BUILD_DIR/assets/locales" "$BUILD_DIR/assets/translations/pt-BR" "$BUILD_DIR/assets/fonts"

python3 - "$DATA_ROOT" "$BUILD_DIR" <<'PY'
import hashlib, pathlib, sys, zipfile
root = pathlib.Path(sys.argv[1])
out = pathlib.Path(sys.argv[2])
patterns = [
    'generated/disc.json',
    'generated/*.exe',
    'generated/english/disc.json',
    'generated/english/*.exe',
    'generated/english/disc.iso',
    'original.iso',
]
files = []
for pat in patterns:
    matches = sorted(root.glob(pat))
    if len(matches) != 1:
        raise SystemExit(f'expected exactly one {pat} under {root}, got {len(matches)}')
    f = matches[0]
    name = 'original.iso' if f.name == 'original.iso' else f.relative_to(root).as_posix()
    files.append((name, f))
# keep deterministic order
files.sort(key=lambda x: x[0])
with zipfile.ZipFile(out / 'LondonData.zip', 'w', zipfile.ZIP_STORED) as z:
    for name, f in files:
        z.write(f, name)
with open(out / 'private.txt', 'w', encoding='ascii') as p:
    for name, f in files:
        p.write(f"{name} {f.stat().st_size} {hashlib.sha256(f.read_bytes()).hexdigest()}\n")
print(f'LondonData.zip: {len(files)} entries, {(out / "LondonData.zip").stat().st_size} bytes')
PY

cp "$BUILD_DIR/private.txt" "$BUILD_DIR/assets/private.txt"
cp locales/*.json "$BUILD_DIR/assets/locales/"
cp -R translations/pt-BR/. "$BUILD_DIR/assets/translations/pt-BR/"
cp assets/fonts/* "$BUILD_DIR/assets/fonts/"
python3 - "$DATA_ROOT" "$BUILD_DIR/assets" <<'PY'
import pathlib, shutil, sys
root = pathlib.Path(sys.argv[1])
out = pathlib.Path(sys.argv[2])
patterns = ['generated/*.exe', 'generated/disc.json',
            'generated/english/disc.json', 'generated/english/*.exe',
            'generated/english/disc.iso', 'original.iso']
for pattern in patterns:
    for f in sorted(root.glob(pattern)):
        dest = out / f.relative_to(root)
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(f, dest)
print('assets generated data copied')
PY
python3 - "$BUILD_DIR/assets" <<'PY'
import pathlib, sys
root = pathlib.Path(sys.argv[1])
entries = sorted(p.relative_to(root).as_posix() for p in root.rglob('*') if p.is_file())
(root / 'bundle.txt').write_text('\n'.join(entries) + '\n', encoding='ascii')
print(f'bundle.txt: {len(entries)} assets')
PY

SDL_JAVA_DIR="$(dirname "$(find /tmp/london-android-arm64/_deps/sdl3-src/android-project/app/src/main/java/org/libsdl/app -maxdepth 1 -name '*.java' | head -1)")"
[[ -d "$SDL_JAVA_DIR" ]] || SDL_JAVA_DIR="$(dirname "$(find /tmp/london-android-x86_64/_deps/sdl3-src/android-project/app/src/main/java/org/libsdl/app -maxdepth 1 -name '*.java' | head -1)")"
[[ -n "$SDL_JAVA_DIR" ]] || { echo 'SDL Java sources not found' >&2; exit 1; }
rm -rf "$BUILD_DIR/classes"/* "$BUILD_DIR/package"/*
mkdir -p "$BUILD_DIR/classes" "$BUILD_DIR/package"
javac -encoding UTF-8 -source 8 -target 8 \
  -bootclasspath "$BUILD_TOOLS/core-lambda-stubs.jar:$ANDROID_JAR" \
  -d "$BUILD_DIR/classes" \
  "$SDL_JAVA_DIR"/*.java android/ImportActivity.java android/GameActivity.java android/UpdateCheck.java
jar cf "$BUILD_DIR/classes.jar" -C "$BUILD_DIR/classes" .
"$BUILD_TOOLS/d8" --lib "$ANDROID_JAR" --min-api 26 --output "$BUILD_DIR/package" "$BUILD_DIR/classes.jar"

for abi in arm64-v8a x86_64; do
  case "$abi" in
    arm64-v8a) build="$ARM64_BUILD" ;;
    x86_64) build="$X86_BUILD" ;;
  esac
  mkdir -p "$BUILD_DIR/package/lib/$abi"
  for so in libmain.so libprogram.so libprogram_en.so; do
    [[ -f "$build/$so" ]] || { echo "missing $build/$so" >&2; exit 1; }
    cp "$build/$so" "$BUILD_DIR/package/lib/$abi/"
  done
  # Android only extracts native libraries directly under lib/<abi>/; SDL3
  # must sit beside libmain.so or System.loadLibrary("SDL3") fails on a fresh
  # install.
  cp "$build/_deps/sdl3-build/libSDL3.so" "$BUILD_DIR/package/lib/$abi/"
done

"$BUILD_TOOLS/aapt2" compile --dir android/res -o "$BUILD_DIR/res.zip"
"$BUILD_TOOLS/aapt2" link -o "$BUILD_DIR/unsigned.apk" -I "$ANDROID_JAR" --manifest android/AndroidManifest.xml -R "$BUILD_DIR/res.zip"
jar uf "$BUILD_DIR/unsigned.apk" -C "$BUILD_DIR/package" . -C "$BUILD_DIR" assets
"$BUILD_TOOLS/zipalign" -f 4 "$BUILD_DIR/unsigned.apk" "$BUILD_DIR/aligned.apk"

KEY="$HOME/tools/london-debug.jks"
if [[ ! -f "$KEY" ]]; then
  keytool -genkeypair -keystore "$KEY" -storepass android -keypass android \
    -alias londondebug -keyalg RSA -keysize 2048 -validity 10000 \
    -dname 'CN=London Local'
fi
"$BUILD_TOOLS/apksigner" sign --ks "$KEY" --ks-pass pass:android \
  --out "$OUT_DIR/LondonRecompiled-v0.7.0.apk" "$BUILD_DIR/aligned.apk"
"$BUILD_TOOLS/apksigner" verify --verbose "$OUT_DIR/LondonRecompiled-v0.7.0.apk"
"$BUILD_TOOLS/aapt" dump badging "$OUT_DIR/LondonRecompiled-v0.7.0.apk" | grep -E 'native-code|sdkVersion|launchable-activity'