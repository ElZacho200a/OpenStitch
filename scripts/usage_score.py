#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Note de fréquence d'usage de chaque outil de Studio (1 à 5), pour l'ergonomie.

Croise l'inventaire `qa/tool-usage-inventory.csv` (un outil = une ligne : ses identifiants
dans le journal, son emplacement dans l'interface, une fréquence attendue argumentée) avec le
journal d'usage local lu par `usage_report.py`.

    python scripts/usage_score.py                        # tableau Markdown
    python scripts/usage_score.py --csv > notes.csv
    python scripts/usage_score.py --dir D:\\kpi --unmatched 30

Méthode (docs/desktop-v2/40-check-up-v1.md) :
  * geste : les événements d'un même outil espacés de moins de `--gap` secondes dans une même
    séance comptent pour un seul geste (un curseur qu'on fait glisser écrit des dizaines de lignes,
    un clic sur l'outil s'écrit aussi en changement d'outil) ;
  * séance active : au moins 3 gestes (les ouvertures-fermetures à vide ne comptent pas) ;
  * note observée : part des séances actives où l'outil sert (≥ 25 % : 5, ≥ 10 % : 4, ≥ 3 % : 3,
    au moins deux séances : 2, sinon 1) ;
  * note finale : moyenne de la note observée et de la note attendue, arrondie au supérieur ;
    la note attendue seule pour un outil jamais vu. Le journal ne reflète qu'un utilisateur : la
    note attendue corrige ses habitudes (exemple : il exporte rarement, une brodeuse à chaque
    projet).
"""

from __future__ import annotations

import argparse
import collections
import csv
import datetime as dt
import fnmatch
import io
import math
import sys
from dataclasses import dataclass, field
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import usage_report  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_INVENTORY = ROOT / "qa" / "tool-usage-inventory.csv"

LABELS = {5: "Constant", 4: "Fréquent", 3: "Régulier", 2: "Occasionnel", 1: "Rare"}
# Visibilité de l'emplacement : 3 = toujours à l'écran, 2 = dans un panneau ouvert, 1 = caché
# (menu, onglet, sous-menu, palette ou raccourci seul).
PROMINENCE = {"entete": 3, "rail": 3, "barre": 3, "canevas": 3, "barre-etat": 3,
              "panneau": 2, "onglet": 1, "sous-menu": 1, "menu": 1, "palette": 1, "raccourci": 1}


@dataclass
class Tool:
    ident: str
    name: str
    space: str
    family: str
    access: str
    patterns: list[str]
    expected: int
    why: str
    gestures: int = 0
    sessions: set = field(default_factory=set)

    def observed(self, active_sessions: int) -> int | None:
        return observed_score(len(self.sessions), active_sessions)

    def final(self, active_sessions: int) -> int:
        return final_score(self.observed(active_sessions), self.expected)


def observed_score(sessions: int, active_sessions: int) -> int | None:
    if sessions <= 0 or active_sessions <= 0:
        return None
    share = sessions / active_sessions
    if share >= 0.25:
        return 5
    if share >= 0.10:
        return 4
    if share >= 0.03:
        return 3
    return 2 if sessions >= 2 else 1


def final_score(observed: int | None, expected: int) -> int:
    if observed is None:
        return expected
    return int(math.floor((observed + expected) / 2 + 0.5))


def advice(tool: Tool, note: int, observed: int | None) -> str:
    """Recommandation d'emplacement : un outil fréquent doit être à un clic, un rare discret."""
    prominence = PROMINENCE.get(tool.access, 2)
    notes = []
    if note >= 4 and prominence == 1 and tool.access != "raccourci":
        notes.append("à remonter (fréquent mais caché)")
    if note <= 1 and prominence == 3:
        notes.append("à reléguer (rare mais toujours visible)")
    if observed is not None and abs(observed - tool.expected) >= 2:
        notes.append("usage observé ≠ attendu")
    if observed is None and tool.expected >= 3:
        notes.append("jamais vu dans le journal")
    return " ; ".join(notes)


def load_inventory(path: Path) -> list[Tool]:
    tools = []
    with path.open(encoding="utf-8", newline="") as handle:
        for row in csv.DictReader(handle):
            patterns = [p.strip() for p in row["motifs"].split(";") if p.strip()]
            tools.append(Tool(row["id"], row["outil"], row["espace"], row["famille"], row["acces"],
                              patterns, int(row["attendu"]), row["justification"]))
    return tools


def match(tools: list[Tool], key: str) -> Tool | None:
    """Premier outil de l'inventaire dont un motif reconnaît `type:identifiant`."""
    for tool in tools:
        if any(fnmatch.fnmatchcase(key, pattern) for pattern in tool.patterns):
            return tool
    return None


def _time(event: dict) -> dt.datetime | None:
    try:
        return dt.datetime.fromisoformat(str(event.get("t", "")))
    except ValueError:
        return None


def score(tools: list[Tool], events: list[dict], gap: float = 2.0) -> dict:
    """Remplit gestes et séances de chaque outil ; renvoie les totaux et les identifiants orphelins."""
    timed = [(e, _time(e)) for e in events if e.get("k") != "session"]
    timed = [(e, t) for e, t in timed if t is not None]
    timed.sort(key=lambda pair: (str(pair[0].get("sid", "")), pair[1]))
    last: dict[tuple, dt.datetime] = {}
    per_session = collections.Counter()
    unmatched = collections.Counter()
    cache: dict[str, Tool | None] = {}
    for event, when in timed:
        key = f'{event["k"]}:{event["id"]}'
        if key not in cache:
            cache[key] = match(tools, key)
        tool = cache[key]
        sid = str(event.get("sid", ""))
        slot = (sid, tool.ident if tool else key)
        previous = last.get(slot)
        last[slot] = when
        if previous is not None and (when - previous).total_seconds() < gap:
            continue
        per_session[sid] += 1
        if tool is None:
            unmatched[key] += 1
            continue
        tool.gestures += 1
        tool.sessions.add(sid)
    active = {sid for sid, count in per_session.items() if count >= 3}
    for tool in tools:
        tool.sessions &= active
    matched = sum(t.gestures for t in tools)
    return {"active_sessions": len(active), "sessions": len(per_session),
            "gestures": matched + sum(unmatched.values()), "matched": matched,
            "unmatched": unmatched}


def rows(tools: list[Tool], active: int) -> list[dict]:
    out = []
    for tool in tools:
        observed = tool.observed(active)
        note = tool.final(active)
        out.append({"id": tool.ident, "outil": tool.name, "espace": tool.space,
                    "famille": tool.family, "acces": tool.access, "gestes": tool.gestures,
                    "seances": len(tool.sessions),
                    "part": round(100.0 * len(tool.sessions) / active, 1) if active else 0.0,
                    "observee": observed if observed is not None else "",
                    "attendue": tool.expected, "note": note, "frequence": LABELS[note],
                    "conseil": advice(tool, note, observed), "justification": tool.why})
    out.sort(key=lambda r: (-r["note"], -r["gestes"], r["outil"]))
    return out


def markdown(table: list[dict], totals: dict, unmatched_top: int) -> str:
    lines = [
        f'Séances actives : {totals["active_sessions"]} sur {totals["sessions"]} ; '
        f'gestes : {totals["gestures"]}, dont {totals["matched"]} rattachés à un outil '
        f'({100.0 * totals["matched"] / max(1, totals["gestures"]):.0f} %).', "",
        "| Note | Fréquence | Outil | Espace | Accès | Gestes | Séances | Observée | Attendue | Conseil |",
        "|---:|---|---|---|---|---:|---:|---:|---:|---|",
    ]
    for r in table:
        share = f'{r["seances"]} ({r["part"]:.0f} %)' if r["seances"] else "0"
        lines.append(f'| {r["note"]} | {r["frequence"]} | {r["outil"]} | {r["espace"]} | {r["acces"]} | '
                     f'{r["gestes"]} | {share} | {r["observee"] or "–"} | {r["attendue"]} | {r["conseil"]} |')
    if unmatched_top:
        lines += ["", f"Identifiants non rattachés (les {unmatched_top} plus fréquents) :", ""]
        for key, count in totals["unmatched"].most_common(unmatched_top):
            lines.append(f"- `{key}` : {count}")
    return "\n".join(lines) + "\n"


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--dir", action="append", type=Path, help="dossier du journal (répétable)")
    parser.add_argument("--inventory", type=Path, default=DEFAULT_INVENTORY)
    parser.add_argument("--since", help="AAAA-MM-JJ : ignorer les événements antérieurs")
    parser.add_argument("--gap", type=float, default=2.0, help="secondes fusionnées en un geste")
    parser.add_argument("--unmatched", type=int, default=0, help="lister les N identifiants orphelins")
    parser.add_argument("--csv", action="store_true", help="sortie CSV au lieu de Markdown")
    args = parser.parse_args(argv)

    tools = load_inventory(args.inventory)
    events, _ = usage_report.read_events(args.dir or [usage_report.default_dir()])
    if args.since:
        events = [e for e in events if str(e.get("t", ""))[:10] >= args.since]
    totals = score(tools, events, args.gap)
    table = rows(tools, totals["active_sessions"])
    if args.csv:
        buffer = io.StringIO()
        writer = csv.DictWriter(buffer, fieldnames=list(table[0].keys()) if table else ["id"])
        writer.writeheader()
        writer.writerows(table)
        sys.stdout.write(buffer.getvalue())
    else:
        sys.stdout.write(markdown(table, totals, args.unmatched))
    return 0


if __name__ == "__main__":
    sys.exit(main())
