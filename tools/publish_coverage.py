#!/usr/bin/env python3
"""Publish aggregate pt-BR game-text coverage into the translation package.

Reads the private inventory report (tools/dev/visible_text.py -> coverage.json)
and writes a small, count-only file at translations/pt-BR/coverage.json. The
launcher reads that file from the installed package to show the real percentage
of the game translated. Only aggregate counts are copied: never paths, per-ID
inventory rows, conflicts.json or captured screens.

Usage:
    python3 tools/publish_coverage.py [--source build-linux/map/coverage.json]
                                      [--out translations/pt-BR/coverage.json]
                                      [--check]
"""
import argparse
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SCHEMA = "london-ptbr-coverage-v1"
TEXT_GROUPS = ("dialogos", "menus-ui", "itens-habilidades")
SCENE_GROUP = "imagens-cenas"


def percent(translated, total):
    return round(100 * translated / total, 1) if total else 0.0


def count(value, name):
    if isinstance(value, bool) or not isinstance(value, int) or value < 0:
        raise ValueError(f"{name}: expected a non-negative integer")
    return value


def sanitize(source):
    """Return the public, whitelisted coverage document for a source report."""
    if not isinstance(source, dict) or not isinstance(source.get("groups"), dict):
        raise ValueError("source coverage has no groups object")
    src_groups = source["groups"]
    groups = {}
    totals = {"ids": 0, "translated_ids": 0, "conflict_ids": 0}
    for key in TEXT_GROUPS:
        g = src_groups.get(key)
        if not isinstance(g, dict):
            raise ValueError(f"missing group: {key}")
        ids = count(g.get("ids"), f"{key}.ids")
        translated = count(g.get("translated_ids"), f"{key}.translated_ids")
        conflicts = count(g.get("conflict_ids", 0), f"{key}.conflict_ids")
        if translated > ids:
            raise ValueError(f"{key}: translated_ids exceeds ids")
        if conflicts > ids:
            raise ValueError(f"{key}: conflict_ids exceeds ids")
        pct = percent(translated, ids)
        if "percent" in g and abs(float(g["percent"]) - pct) > 0.05:
            raise ValueError(f"{key}: stale percent")
        groups[key] = {"ids": ids, "translated_ids": translated,
                       "conflict_ids": conflicts, "percent": pct}
        totals["ids"] += ids
        totals["translated_ids"] += translated
        totals["conflict_ids"] += conflicts
    scenes = src_groups.get(SCENE_GROUP)
    if not isinstance(scenes, dict):
        raise ValueError(f"missing group: {SCENE_GROUP}")
    groups[SCENE_GROUP] = {"ids": count(scenes.get("ids"), f"{SCENE_GROUP}.ids"),
                           "inspection": True}
    overall = source.get("overall_text")
    if not isinstance(overall, dict):
        raise ValueError("source coverage has no overall_text object")
    for key in ("ids", "translated_ids", "conflict_ids"):
        if overall.get(key) != totals[key]:
            raise ValueError(f"overall_text.{key} disagrees with text groups")
    pct = percent(totals["translated_ids"], totals["ids"])
    if "percent" in overall and abs(float(overall["percent"]) - pct) > 0.05:
        raise ValueError("overall_text: stale percent")
    return validate_package({
        "schema": SCHEMA,
        "groups": groups,
        "overall_text": {**totals, "percent": pct},
    })


def render(doc):
    return json.dumps(doc, ensure_ascii=False, indent=2) + "\n"


def validate_package(doc):
    """Validate a public translations/pt-BR/coverage.json document."""
    if not isinstance(doc, dict) or doc.get("schema") != SCHEMA:
        raise ValueError("unsupported coverage schema")
    groups = doc.get("groups")
    if not isinstance(groups, dict):
        raise ValueError("coverage groups missing")
    ids = translated = conflicts = 0
    for key in TEXT_GROUPS:
        g = groups.get(key)
        if not isinstance(g, dict):
            raise ValueError(f"missing group: {key}")
        gids = count(g.get("ids"), f"{key}.ids")
        gtr = count(g.get("translated_ids"), f"{key}.translated_ids")
        gcf = count(g.get("conflict_ids", 0), f"{key}.conflict_ids")
        if gtr > gids or gcf > gids:
            raise ValueError(f"{key}: invalid counts")
        if abs(float(g.get("percent", -1)) - percent(gtr, gids)) > 0.05:
            raise ValueError(f"{key}: stale percent")
        ids += gids
        translated += gtr
        conflicts += gcf
    scenes = groups.get(SCENE_GROUP)
    if not isinstance(scenes, dict) or scenes.get("inspection") is not True:
        raise ValueError(f"missing inspection group: {SCENE_GROUP}")
    count(scenes.get("ids"), f"{SCENE_GROUP}.ids")
    overall = doc.get("overall_text")
    if not isinstance(overall, dict):
        raise ValueError("overall_text missing")
    if count(overall.get("ids"), "overall_text.ids") != ids:
        raise ValueError("overall_text.ids disagrees with text groups")
    if count(overall.get("translated_ids"), "overall_text.translated_ids") != translated:
        raise ValueError("overall_text.translated_ids disagrees with text groups")
    if count(overall.get("conflict_ids", 0), "overall_text.conflict_ids") != conflicts:
        raise ValueError("overall_text.conflict_ids disagrees with text groups")
    if abs(float(overall.get("percent", -1)) - percent(translated, ids)) > 0.05:
        raise ValueError("overall_text: stale percent")
    if ids <= 0:
        raise ValueError("overall_text.ids must be positive")
    return doc


def publish(source_path, out_path):
    source_path, out_path = Path(source_path), Path(out_path)
    doc = sanitize(json.loads(source_path.read_text(encoding="utf-8")))
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(render(doc), encoding="utf-8")
    return doc


def check(source_path, out_path):
    source_path, out_path = Path(source_path), Path(out_path)
    expected = sanitize(json.loads(source_path.read_text(encoding="utf-8")))
    if not out_path.is_file():
        return False
    try:
        actual = json.loads(out_path.read_text(encoding="utf-8"))
    except ValueError:
        return False
    return actual == expected


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=ROOT / "build-linux" / "map" / "coverage.json")
    parser.add_argument("--out", type=Path, default=ROOT / "translations" / "pt-BR" / "coverage.json")
    parser.add_argument("--check", action="store_true",
                        help="Exit 1 when the package file is missing or differs from the source report")
    args = parser.parse_args()
    if args.check:
        if not check(args.source, args.out):
            raise SystemExit(f"Out of date or missing: {args.out}")
        print("coverage package data is up to date")
        return
    doc = publish(args.source, args.out)
    overall = doc["overall_text"]
    print(f"{args.out}: {overall['translated_ids']}/{overall['ids']} text IDs "
          f"({overall['percent']}%)")


if __name__ == "__main__":
    main()
