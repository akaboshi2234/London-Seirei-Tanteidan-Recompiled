#!/usr/bin/env python3
"""Validate the launcher guide data (docs/guide) for structure and locale coverage.

Checks:
- every key referenced by guide.json exists, is non-empty and is a string in all 10 locales;
- every locale has the same key set as pt-BR (the reference language, including ui.* strings);
- placeholders like {n} match pt-BR;
- every location/item/chapter reference in guide.json resolves;
- map edges and pickups reference known nodes and items.

Usage: python3 tools/guide_validate.py [--quiet]
Exit code 0 when the guide is consistent.
"""
import json, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GUIDE = os.path.join(ROOT, "docs", "guide")
LANGUAGES = ["pt-BR", "en-US", "es-ES", "fr-FR", "de-DE", "it-IT", "ja-JP", "ko-KR", "zh-CN", "zh-TW"]


def load(path):
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def referenced_keys(structure):
    keys = []
    for ch in structure["chapters"]:
        keys += [ch["titleKey"], ch["summaryKey"]]
        if ch.get("tipKey"):
            keys.append(ch["tipKey"])
        keys += [s["textKey"] for s in ch["steps"]]
    for sc in structure["sideCases"]:
        keys += [sc["titleKey"], sc["howKey"]]
    for it in structure["items"]:
        keys.append(f"item.{it}.name")
    for li in structure["lostItems"]:
        keys.append(li["howKey"])
    for n in structure["map"]["nodes"]:
        keys.append(f"loc.{n['id']}.name")
    for m in structure["map"]["metro"]:
        keys.append(m["nameKey"])
    for p in structure["map"]["pois"]:
        keys.append(p["nameKey"])
    return keys


def validate():
    errors = []
    structure = load(os.path.join(GUIDE, "guide.json"))
    if structure.get("schema") != "london-guide-v1":
        errors.append("unexpected schema")
    if structure.get("languages") != LANGUAGES:
        errors.append("language list mismatch")
    refs = referenced_keys(structure)
    rset = set(refs)
    if len(structure["chapters"]) != structure.get("chapterCount", 0):
        errors.append("chapterCount mismatch")
    numbers = [c["number"] for c in structure["chapters"]]
    if numbers != list(range(structure.get("chapterCount", 0))):
        errors.append("chapters must be numbered from 0 to 19 in order")

    nodes = {n["id"] for n in structure["map"]["nodes"]}
    if len(nodes) != len(structure["map"]["nodes"]):
        errors.append("duplicate map node ids")
    for ch in structure["chapters"]:
        for s in ch["steps"]:
            for loc in s["locations"]:
                if loc not in nodes:
                    errors.append(f"step {s['id']} uses unknown location {loc}")
    items = set(structure["items"])
    for li in structure["lostItems"]:
        if li["location"] not in nodes:
            errors.append(f"lost item {li['id']} uses unknown location {li['location']}")
        if "item" in li and li["item"] not in items:
            errors.append(f"lost item {li['id']} uses unknown item {li['item']}")
        if "item" not in li and "money" not in li:
            errors.append(f"lost item {li['id']} has neither item nor money")
    for p in structure["pickups"]:
        if p["location"] and p["location"] not in nodes:
            errors.append(f"pickup uses unknown location {p['location']}")
        if p["item"] not in items:
            errors.append(f"pickup uses unknown item {p['item']}")
    for e in structure["map"]["edges"]:
        for n in e:
            if n not in nodes:
                errors.append(f"edge uses unknown node {n}")
    for p in structure["map"]["pois"]:
        if p["node"] not in nodes:
            errors.append(f"poi {p['id']} uses unknown node {p['node']}")
    for c in structure["chapters"]:
        for n in structure["map"]["nodes"]:
            if n.get("parent") and n["parent"] not in nodes:
                errors.append(f"node {n['id']} has unknown parent {n['parent']}")
        break
    side_ids = {s["id"] for s in structure["sideCases"]}
    chapter_numbers = set(numbers)
    for sc in structure["sideCases"]:
        if sc["chapter"] not in chapter_numbers:
            errors.append(f"side case {sc['id']} has bad chapter {sc['chapter']}")
        if "pounds" not in sc.get("reward", {}) and "item" not in sc.get("reward", {}):
            missing = sc["id"] not in side_ids
        if "item" in sc.get("reward", {}) and sc["reward"]["item"] not in items:
            errors.append(f"side case {sc['id']} rewards unknown item {sc['reward']['item']}")
    for ch in structure["chapters"]:
        for sid in ch.get("sideCases", []):
            if sid not in side_ids:
                errors.append(f"chapter {ch['id']} references unknown side case {sid}")

    locales = {}
    for lang in LANGUAGES:
        path = os.path.join(GUIDE, "locales", f"{lang}.json")
        if not os.path.exists(path):
            errors.append(f"missing locale file {lang}.json")
            continue
        locales[lang] = load(path)
    pt = locales.get("pt-BR", {})
    ui_keys = {k for k in pt if k.startswith("ui.")}
    required = rset | ui_keys
    for k in ui_keys:
        if k not in rset and not re.match(r"^ui\.[A-Za-z0-9_.]+$", k):
            errors.append(f"bad ui key {k}")
    for lang, loc in locales.items():
        missing = sorted(required - set(loc))
        extra = sorted(set(loc) - required)
        empty = sorted(k for k in required & set(loc) if not isinstance(loc[k], str) or not loc[k].strip())
        if missing:
            errors.append(f"{lang}: {len(missing)} missing keys, e.g. {missing[:4]}")
        if extra:
            errors.append(f"{lang}: {len(extra)} unexpected keys, e.g. {extra[:4]}")
        if empty:
            errors.append(f"{lang}: {len(empty)} empty keys, e.g. {empty[:4]}")
        for k in required & set(loc) & set(pt):
            a = sorted(set(re.findall(r"\{[a-z]+\}", pt[k])))
            b = sorted(set(re.findall(r"\{[a-z]+\}", loc[k])))
            if a != b:
                errors.append(f"{lang}: placeholder mismatch in {k}: {a} vs {b}")
    stats = {"keys": len(required), "locales": len(locales), "chapters": len(structure["chapters"]),
             "sideCases": len(structure["sideCases"]), "lostItems": len(structure["lostItems"]),
             "pickups": len(structure["pickups"]), "mapNodes": len(structure["map"]["nodes"]),
             "mapEdges": len(structure["map"]["edges"])}
    return errors, stats


def main():
    errors, stats = validate()
    quiet = "--quiet" in sys.argv
    if not quiet:
        print("Guide stats:", json.dumps(stats, ensure_ascii=False))
    if errors:
        print(f"FAIL: {len(errors)} problem(s)")
        for e in errors:
            print(" -", e)
        return 1
    print(f"PASS guide: {stats['keys']} keys x {stats['locales']} locales, "
          f"{stats['chapters']} chapters, {stats['sideCases']} side cases, "
          f"{stats['lostItems']} lost items, {stats['pickups']} area pickups, "
          f"{stats['mapNodes']} map nodes, {stats['mapEdges']} map edges")
    return 0


if __name__ == "__main__":
    sys.exit(main())
