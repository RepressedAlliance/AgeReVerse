import copy
import json
from pathlib import Path
import runpy
import unittest


SCRIPT = Path(__file__).resolve().parents[1] / "sync_player_releases.py"
SYNC = runpy.run_path(str(SCRIPT))
ROOT = SYNC["ROOT"]
BASE = SYNC["BASE"]
HEADER = r"\| Game \| Version \| Download \|"
TABLE = "| Game | Version | Download |\n| --- | --- | --- |\n"
ROW = "| [PM](https://store.steampowered.com/app/889710/) | old | [wrong](/wrong.zip) |\n"


class ReleaseSyncTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.index = json.loads((ROOT / SYNC["INDEX"]).read_text(encoding="utf-8"))
        cls.pm = SYNC["releases"](cls.index, ROOT)["pm"]

    def render_table(self, text, notes_only=False):
        doc = SYNC["Document"]("fixture.md", text)
        doc.markdown(HEADER, {"889710": self.pm}, lambda p: (
            p.version, p.link("Notes") if notes_only else f"[Download]({p.download}) · {p.link('Notes')}"
        ))
        return doc

    def test_repairs_wrong_version_download_and_missing_notes(self):
        doc = self.render_table(TABLE + ROW)
        self.assertIn(f"| {self.pm.version} | [Download]({self.pm.download})", doc.text)
        self.assertIn(f"[Notes]({self.pm.notes})", doc.text)
        self.assertEqual(self.render_table(doc.text).text, doc.text)

    def test_keeps_historical_tables_outside_the_current_section(self):
        history = "\n| Game | Preserved version | Download |\n| --- | --- | --- |\n" + ROW
        doc = self.render_table(TABLE + ROW + history, notes_only=True)
        self.assertNotIn(self.pm.download, doc.text)
        self.assertTrue(doc.text.endswith(history))

    def test_rejects_missing_duplicate_and_unindexed_rows(self):
        for rows, error in (
            ("", "missing current release rows"),
            (ROW + ROW, "duplicate current release row"),
            (ROW.replace("889710", "123"), "game in the release index"),
        ):
            with self.subTest(error=error), self.assertRaisesRegex(ValueError, error):
                self.render_table(TABLE + rows)

    def test_hidden_rows_do_not_satisfy_the_check(self):
        for text in (f"<!--\n{TABLE}{ROW}-->", f"```markdown\n{TABLE}{ROW}```"):
            with self.subTest(text=text), self.assertRaisesRegex(ValueError, "expected at least one match"):
                self.render_table(text)

    def test_homepage_does_not_accept_commented_out_rows(self):
        text = ('<table>\n  <tr><th width="48%">游戏</th></tr>\n'
                '<!-- <tr><td><a href="https://store.steampowered.com/app/889710/">PM</a></td>'
                '<td>0.0.1</td><td>old</td></tr> -->\n</table>')
        doc = SYNC["Document"]("README.md", text)
        with self.assertRaisesRegex(ValueError, "missing current release rows"):
            doc.homepage({"889710": self.pm})

    def test_preserves_crlf_checkout_style(self):
        doc = self.render_table((TABLE + ROW).replace("\n", "\r\n"))
        self.assertEqual(doc.newline, "\r\n")
        self.assertNotIn("\r", doc.text)

    def test_rejects_invalid_index_entries(self):
        for change in (
            {"asset_url": "https://example.invalid/wrong.zip"},
            {"release_tag": "../escape"},
            {"version": ""},
            {"manifest_url": f"{BASE}/download/wrong/manifest.json"},
        ):
            index = copy.deepcopy(self.index)
            index["photon_player_packages"][0].update(change)
            with self.subTest(change=change), self.assertRaises(ValueError):
                SYNC["releases"](index, ROOT)
        index["photon_player_packages"] = [self.index["photon_player_packages"][0]] * 2
        with self.assertRaisesRegex(ValueError, "duplicate game ID or release tag"):
            SYNC["releases"](index, ROOT)

    def test_new_photon_version_reaches_all_current_entries(self):
        index = copy.deepcopy(self.index)
        pm = next(item for item in index["photon_player_packages"] if item["game_id"] == "pm")
        old_tag = pm["release_tag"]
        pm.update(version="2.3.4", release_tag="pm-2.3.4", asset_name="PM-2.3.4.zip")
        pm["asset_url"] = f"{BASE}/download/pm-2.3.4/PM-2.3.4.zip"
        for key in ("checksum_url", "manifest_url"):
            pm[key] = pm[key].replace(old_tag, pm["release_tag"])
        docs = {doc.path: doc.text for doc in SYNC["collect"](index, ROOT)}
        for path in ("README.md", *SYNC["DOWNLOAD_TABLES"], "rUGP/README.md", "rUGP/games/README.md",
                     "rUGP/games/photonmelodies/README.md", "rUGP/games/photonmelodies/project.toml"):
            self.assertIn("pm-2.3.4", docs[path], path)
            self.assertNotIn(old_tag, docs[path], path)
        self.assertIn("PM 2.3.4", docs["rUGP/packaging/README.md"])


if __name__ == "__main__":
    unittest.main()
