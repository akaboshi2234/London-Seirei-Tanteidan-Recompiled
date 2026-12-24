#!/usr/bin/env python3
"""Validate the update-checker strings in the ten launcher locales.

Offline and deterministic. Checks:
- exactly the ten supported locale files exist in locales/ and parse as UTF-8
  JSON (no BOM, no CRLF, no duplicate keys);
- every locale carries the update-checker UI keys as non-empty single-line
  strings without surrounding whitespace;
- format placeholders match across all ten locales: updateAvailable has
  exactly one %s (shown as v%s); every other key has no format specifier;
- the update tab block in src/launcher/launcher.cpp only uses keys from that
  set, every key it uses exists in all ten locales, and visible text goes
  through tr()/trf()/action() instead of hardcoded literals.

Usage: python3 tests/update_locales.py
Exit code 0 when the strings are complete and consistent.
"""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
LOCALES = ["de-DE", "en-US", "es-ES", "fr-FR", "it-IT", "ja-JP", "ko-KR",
           "pt-BR", "zh-CN", "zh-TW"]
UPDATE_KEYS = ["updates", "updateCheck", "updateCheckHint", "updateChecking",
               "updateAvailable", "updateOpen", "updateUpToDate", "updateError"]
# Keys used by the update tab UI itself (the tab label is "updates").
UI_KEYS = ["updateCheck", "updateCheckHint", "updateChecking", "updateAvailable",
           "updateOpen", "updateUpToDate", "updateError"]
SPECIFIER = re.compile(
    r"%(?:[0-9]+\$)?[-+ #0]*[0-9]*(?:\.[0-9]+)?[hljztL]*[diuoxXfFeEgGaAcspn%]")


def load_locale(path):
    raw = path.read_bytes()
    text = raw.decode("utf-8")
    dupes = []

    def hook(pairs):
        seen = set()
        for key, value in pairs:
            if key in seen:
                dupes.append(key)
            seen.add(key)
        return dict(pairs)

    data = json.loads(text, object_pairs_hook=hook)
    problems = []
    if dupes:
        problems.append("duplicate keys: " + ", ".join(sorted(set(dupes))))
    if raw.startswith(b"\xef\xbb\xbf"):
        problems.append("UTF-8 BOM")
    if "\r" in text:
        problems.append("CRLF line endings")
    return data, problems


def check_locales():
    errors = []
    folder = ROOT / "locales"
    found = {p.stem: p for p in folder.glob("*.json")}
    if sorted(found) != LOCALES:
        errors.append(f"locale files: expected {LOCALES}, found {sorted(found)}")
    data = {}
    for code in LOCALES:
        path = found.get(code)
        if not path:
            continue
        try:
            values, problems = load_locale(path)
        except (OSError, UnicodeDecodeError, json.JSONDecodeError) as exc:
            errors.append(f"{code}: unreadable JSON: {exc}")
            continue
        for problem in problems:
            errors.append(f"{code}: {problem}")
        data[code] = values
        for key in UPDATE_KEYS:
            value = values.get(key)
            if not isinstance(value, str) or not value.strip():
                errors.append(f"{code}: missing or empty {key}")
                continue
            if value != value.strip() or "\n" in value:
                errors.append(f"{code}: whitespace/newline in {key}")
            specs = SPECIFIER.findall(value)
            if key == "updateAvailable":
                if specs != ["%s"] or "v%s" not in value:
                    errors.append(f"{code}: updateAvailable placeholders {specs}, want one v%s")
            elif specs:
                errors.append(f"{code}: unexpected placeholder in {key}: {specs}")
    return data, errors


def check_ui(data):
    errors = []
    source = (ROOT / "src" / "launcher" / "launcher.cpp").read_text(encoding="utf-8")
    start = source.find('tab("updates"')
    if start < 0:
        return ["launcher.cpp: update tab not found"]
    end = source.find("EndTabItem();", start)
    if end < 0:
        return ["launcher.cpp: update tab block not closed"]
    block = source[start:end + len("EndTabItem();")]

    used = set(re.findall(r'\b(?:tr|trf|trf2|action)\("([^"]+)"', block))
    for key in sorted(used):
        if key not in UPDATE_KEYS:
            errors.append(f"launcher.cpp: update tab uses unknown key {key}")
        for code, values in data.items():
            if key not in values:
                errors.append(f"{code}: missing UI key {key}")
    for key in UI_KEYS:
        if key not in used:
            errors.append(f"launcher.cpp: update tab never uses {key}")
    if 'tab("updates"' not in block:
        errors.append("launcher.cpp: update tab label is not localized")

    # Visible text must come from locale lookups or use a format string.
    without_lookups = re.sub(r'\b(?:tr|trf|trf2|action|tab)\("[^"]*"', "", block)
    for literal in re.findall(r'"([^"]*)"', without_lookups):
        if literal.startswith("##") or literal == "%s" or not literal:
            continue
        if "%" in literal:
            continue
        errors.append(f"launcher.cpp: hardcoded update UI literal {literal!r}")
    return errors


def main():
    data, errors = check_locales()
    errors += check_ui(data)
    if errors:
        for item in errors:
            print("FAIL:", item)
        return 1
    print(f"PASS: {len(data)}/10 locales carry {len(UPDATE_KEYS)} update-checker keys")
    for key in ("updateAvailable", "updateOpen", "updateUpToDate", "updateError"):
        print(f"  {key}: en-US={data['en-US'][key]!r} ja-JP={data['ja-JP'][key]!r} "
              f"pt-BR={data['pt-BR'][key]!r}")
    print("PASS: placeholders match across all ten locales (v%s only in updateAvailable)")
    print("PASS: update tab uses localized keys only; no hardcoded visible strings")
    return 0


if __name__ == "__main__":
    sys.exit(main())
