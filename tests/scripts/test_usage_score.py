# SPDX-License-Identifier: Apache-2.0
"""Tests de la note d'usage des outils (scripts/usage_score.py) et de son inventaire."""

import contextlib
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
import usage_score  # noqa: E402


def event(sid, kind, ident, second, day="2026-12-01"):
    minute, sec = int(second // 60), second % 60
    return {"v": 1, "t": f"{day}T10:{minute:02d}:{sec:06.3f}", "sid": sid, "app": "studio",
            "ver": "0.1", "os": "windows", "k": kind, "id": ident}


def tool(ident, patterns, expected=3, access="panneau"):
    return usage_score.Tool(ident, ident, "Tous", "Test", access, patterns, expected, "")


class UsageScoreTest(unittest.TestCase):
    def test_events_closer_than_the_gap_make_one_gesture(self):
        # Un curseur qu'on fait glisser (5 lignes en 1,2 s) et le double journal clic + outil
        # comptent pour un geste ; un retour 10 s plus tard en est un second.
        knife = tool("knife", ["tool:knife", "click:tool_knife", "key:K"])
        slider = tool("slider", ["control:slider_*"])
        events = [event("a", "click", "tool_knife", 0), event("a", "tool", "knife", 0.1),
                  event("a", "key", "K", 10)]
        events += [event("a", "control", "slider_angle_deg", 20 + 0.3 * i) for i in range(5)]
        totals = usage_score.score([knife, slider], events)
        self.assertEqual(knife.gestures, 2)
        self.assertEqual(slider.gestures, 1)
        self.assertEqual(totals["matched"], 3)

    def test_idle_sessions_do_not_count_as_active(self):
        used = tool("used", ["click:b"])
        events = [event("busy", "click", "b", 3 * i) for i in range(3)]
        events += [event("idle", "click", "b", 0)]  # ouverture-fermeture à vide
        totals = usage_score.score([used], events)
        self.assertEqual(totals["sessions"], 2)
        self.assertEqual(totals["active_sessions"], 1)
        self.assertEqual(used.sessions, {"busy"})

    def test_first_matching_tool_wins_and_unknown_ids_are_reported(self):
        axis = tool("axis", ["click:inspectorFadeEditAxis"])
        fade = tool("fade", ["click:inspectorFade*"])
        totals = usage_score.score([axis, fade], [
            event("a", "click", "inspectorFadeEditAxis", 0),
            event("a", "click", "inspectorFadeCreate", 5),
            event("a", "click", "mystery", 9)])
        self.assertEqual((axis.gestures, fade.gestures), (1, 1))
        self.assertEqual(totals["unmatched"]["click:mystery"], 1)

    def test_observed_score_thresholds(self):
        self.assertIsNone(usage_score.observed_score(0, 100))
        self.assertEqual(usage_score.observed_score(25, 100), 5)
        self.assertEqual(usage_score.observed_score(10, 100), 4)
        self.assertEqual(usage_score.observed_score(3, 100), 3)
        self.assertEqual(usage_score.observed_score(2, 100), 2)
        self.assertEqual(usage_score.observed_score(1, 100), 1)

    def test_final_score_balances_observed_and_expected(self):
        self.assertEqual(usage_score.final_score(None, 4), 4)  # jamais vu : la note attendue
        self.assertEqual(usage_score.final_score(5, 3), 4)
        self.assertEqual(usage_score.final_score(3, 4), 4)  # moitié arrondie au supérieur
        self.assertEqual(usage_score.final_score(1, 1), 1)

    def test_advice_flags_misplaced_tools(self):
        hidden = tool("export", ["click:x"], expected=5, access="menu")
        self.assertIn("à remonter", usage_score.advice(hidden, 4, 3))
        loud = tool("rare", ["click:y"], expected=1, access="rail")
        self.assertIn("à reléguer", usage_score.advice(loud, 1, None))
        shortcut = tool("del", ["key:Del"], expected=5, access="raccourci")
        self.assertEqual(usage_score.advice(shortcut, 5, 5), "")
        self.assertIn("jamais vu", usage_score.advice(tool("t", ["click:z"], 3), 3, None))

    def test_repository_inventory_is_well_formed(self):
        tools = usage_score.load_inventory(usage_score.DEFAULT_INVENTORY)
        self.assertGreater(len(tools), 100)
        idents = [t.ident for t in tools]
        self.assertEqual(len(idents), len(set(idents)), "identifiants en double")
        for t in tools:
            with self.subTest(tool=t.ident):
                self.assertIn(t.expected, range(1, 6))
                self.assertIn(t.access, usage_score.PROMINENCE)
                self.assertTrue(t.patterns)
                for pattern in t.patterns:
                    self.assertRegex(pattern, r"^(click|tool|action|space|key|control):.+")
                self.assertTrue(t.why, "justification manquante")

    def test_command_line_reads_a_folder_and_prints_a_table(self):
        with tempfile.TemporaryDirectory() as tmp:
            rows = [event("a", "tool", "knife", 3 * i) for i in range(3)]
            (Path(tmp) / "usage-2026-12.jsonl").write_text(
                "\n".join(json.dumps(r) for r in rows) + "\n", encoding="utf-8")
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                self.assertEqual(usage_score.main(["--dir", tmp]), 0)
        text = out.getvalue()
        self.assertIn("Séances actives : 1 sur 1", text)
        self.assertIn("| Couteau |", text)


if __name__ == "__main__":
    unittest.main()
