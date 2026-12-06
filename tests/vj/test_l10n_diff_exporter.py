import csv
import json
import pathlib
import sys
import tempfile
import unittest

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from tools import vj_l10n_diff_exporter as exporter


def _seed_locales(locales_dir: pathlib.Path) -> None:
    locales_dir.mkdir(parents=True, exist_ok=True)
    zh = {
        "locale": "zh_CN",
        "entries": {
            "W4_EP1_001": {
                "text": "红侠乔冲入电影世界，启动 VFX 慢速连击！",
                "palette": "DialogueWhite",
                "page_tag": "04",
                "scope": "StoryDialogue",
            },
            "W4_EP1_MISSING": {
                "text": "希尔维娅正在银幕另一端等待救援。",
                "palette": "HeroRed",
                "page_tag": "04",
                "scope": "StoryDialogue",
            },
        },
    }
    en = {
        "locale": "en_US",
        "entries": {
            "W4_EP1_001": {
                "text": "Viewtiful Joe leaps into Movieland and triggers VFX Slow!",
                "palette": "DialogueWhite",
                "page_tag": "04",
                "scope": "StoryDialogue",
            },
        },
    }
    ja = {
        "locale": "ja_JP",
        "entries": {
            "W4_EP1_001": {
                "text": "ビューティフルジョーがムービーランドへ飛び込み、VFXスローを発動！",
                "palette": "DialogueWhite",
                "page_tag": "04",
                "scope": "StoryDialogue",
            },
        },
    }
    for name, doc in (("zh_CN", zh), ("en_US", en), ("ja_JP", ja)):
        (locales_dir / f"{name}.json").write_text(
            json.dumps(doc, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
        )


class TestL10nDiffExporter(unittest.TestCase):
    def test_csv_roundtrip_export_edit_reimport(self):
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            loc_dir = root / "locales"
            _seed_locales(loc_dir)
            csv_path = root / "review.csv"

            rc = exporter.main(
                [
                    "export",
                    "--locales-dir",
                    str(loc_dir),
                    "--out",
                    str(csv_path),
                    "--format",
                    "csv",
                    "--asymmetric-only",
                ]
            )
            self.assertEqual(rc, 0)

            rows = list(csv.DictReader(csv_path.read_text(encoding="utf-8").splitlines()))
            self.assertEqual(len(rows), 1)
            self.assertEqual(rows[0]["key"], "W4_EP1_MISSING")

            rows[0]["en_US"] = "Silvia waits on the other side of the silver screen."
            rows[0]["ja_JP"] = "シルヴィアがスクリーンの向こう側で助けを待っている。"
            with csv_path.open("w", encoding="utf-8", newline="") as f:
                writer = csv.DictWriter(f, fieldnames=list(exporter.CSV_COLUMNS))
                writer.writeheader()
                writer.writerows(rows)

            rc_imp = exporter.main(
                ["import", "--locales-dir", str(loc_dir), "--in", str(csv_path)]
            )
            self.assertEqual(rc_imp, 0)

            en_doc = json.loads((loc_dir / "en_US.json").read_text(encoding="utf-8"))
            self.assertIn("W4_EP1_MISSING", en_doc["entries"])
            self.assertEqual(
                en_doc["entries"]["W4_EP1_MISSING"]["text"],
                "Silvia waits on the other side of the silver screen.",
            )

    def test_json_roundtrip_prefix_export_and_reimport(self):
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            loc_dir = root / "locales"
            _seed_locales(loc_dir)
            json_path = root / "subset.json"

            exporter.export_bundle(loc_dir, json_path, fmt="json", prefixes=["W4_EP1_"])
            bundle = json.loads(json_path.read_text(encoding="utf-8"))
            self.assertEqual(bundle["count"], 2)
            bundle["entries"]["W4_EP1_MISSING"]["en_US"] = "Silvia awaits rescue beyond the screen."
            bundle["entries"]["W4_EP1_MISSING"]["ja_JP"] = "シルヴィアが救助を待っている。"
            json_path.write_text(json.dumps(bundle, ensure_ascii=False, indent=2), encoding="utf-8")

            res = exporter.import_reviewed_bundle(json_path, loc_dir)
            self.assertEqual(res["imported_keys"], 2)
            self.assertEqual(res["locales"]["ja_JP"]["total"], 2)

    def test_rejects_overflowing_page_and_accidental_printf(self):
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            loc_dir = root / "locales"
            _seed_locales(loc_dir)
            bad_json = root / "bad.json"

            # Overflowing <04> page (>160 cols)
            bad_payload = {
                "entries": {
                    "W4_EP1_OVERFLOW": {
                        "palette": "DialogueWhite",
                        "scope": "StoryDialogue",
                        "page_tag": "04",
                        "zh_CN": "红侠乔" * 35,
                        "en_US": "A" * 170,
                        "ja_JP": "テスト",
                    }
                }
            }
            bad_json.write_text(json.dumps(bad_payload, ensure_ascii=False), encoding="utf-8")
            with self.assertRaises(ValueError) as ctx1:
                exporter.import_reviewed_bundle(bad_json, loc_dir)
            self.assertIn("limit 160", str(ctx1.exception))

            # Accidental '% f' printf sequence
            bad_printf = {
                "entries": {
                    "W4_EP1_PRINTF": {
                        "palette": "DialogueWhite",
                        "scope": "StoryDialogue",
                        "page_tag": "04",
                        "zh_CN": "伤害提升 200% 触发",
                        "en_US": "Boosts damage by 200% for heroic attacks.",
                        "ja_JP": "ダメージが200%上昇する。",
                    }
                }
            }
            bad_json.write_text(json.dumps(bad_printf, ensure_ascii=False), encoding="utf-8")
            with self.assertRaises(ValueError) as ctx2:
                exporter.import_reviewed_bundle(bad_json, loc_dir)
            self.assertIn("accidental printf", str(ctx2.exception))


if __name__ == "__main__":
    unittest.main()
