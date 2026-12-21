import json
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from publish_coverage import SCHEMA, check, publish, sanitize, validate_package


def sample():
    return {
        "groups": {
            "dialogos": {"ids": 100, "translated_ids": 66, "conflict_ids": 2,
                         "percent": 66.0, "occurrences": 300},
            "menus-ui": {"ids": 25, "translated_ids": 5, "conflict_ids": 1,
                         "percent": 20.0},
            "itens-habilidades": {"ids": 4, "translated_ids": 1, "conflict_ids": 0,
                                  "percent": 25.0},
            "imagens-cenas": {"ids": 9, "translated_ids": 0, "percent": 0.0},
        },
        "overall_text": {"ids": 129, "translated_ids": 72, "conflict_ids": 3,
                         "percent": 55.8},
        "definitions": {"id": "private prose"},
    }


class PublishCoverage(unittest.TestCase):
    def test_sanitizes_counts_only(self):
        doc = sanitize(sample())
        self.assertEqual(doc["schema"], SCHEMA)
        self.assertEqual(set(doc["groups"]), {"dialogos", "menus-ui", "itens-habilidades",
                                              "imagens-cenas"})
        self.assertEqual(doc["overall_text"], {"ids": 129, "translated_ids": 72,
                                               "conflict_ids": 3, "percent": 55.8})
        self.assertEqual(doc["groups"]["imagens-cenas"], {"ids": 9, "inspection": True})
        text = json.dumps(doc)
        self.assertNotIn("private prose", text)
        self.assertNotIn("occurrences", text)

    def test_rejects_inconsistent_totals(self):
        src = sample()
        src["overall_text"]["translated_ids"] = 73
        with self.assertRaises(ValueError):
            sanitize(src)

    def test_rejects_stale_percent(self):
        src = sample()
        src["groups"]["dialogos"]["percent"] = 70.0
        with self.assertRaises(ValueError):
            sanitize(src)

    def test_publish_and_check(self):
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / "coverage.json"
            out = Path(tmp) / "pkg" / "coverage.json"
            src.write_text(json.dumps(sample()), encoding="utf-8")
            self.assertFalse(check(src, out))
            publish(src, out)
            self.assertTrue(check(src, out))
            self.assertEqual(json.loads(out.read_text(encoding="utf-8"))["overall_text"]["percent"], 55.8)
            out.write_text("{}", encoding="utf-8")
            self.assertFalse(check(src, out))

    def test_validate_package(self):
        doc = sanitize(sample())
        self.assertIs(validate_package(doc), doc)
        broken = json.loads(json.dumps(doc))
        broken["overall_text"]["percent"] = 10.0
        with self.assertRaises(ValueError):
            validate_package(broken)


if __name__ == "__main__":
    unittest.main()
