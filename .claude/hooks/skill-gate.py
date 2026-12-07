#!/usr/bin/env python3
"""Hook Claude Code : refuse une edition ou un commit tant que les skills lies ne sont pas charges.

Table de correspondance : .claude/skill-routing.json.
Etat par session (et par sous-agent) : build/skill-gate/.
Contournement reserve a l'utilisateur : SKILL_GATE_BYPASS=1 dans l'environnement de Claude Code.
Toute erreur interne laisse passer (exit 0) : un hook casse ne doit pas bloquer le depot.
"""
from __future__ import annotations

import fnmatch
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(os.environ.get("CLAUDE_PROJECT_DIR") or Path(__file__).resolve().parents[2])
ROUTING = ROOT / ".claude" / "skill-routing.json"
STATE = ROOT / "build" / "skill-gate"
EDIT_TOOLS = {"Edit", "Write", "MultiEdit", "NotebookEdit"}
SHELL_TOOLS = {"Bash", "PowerShell"}


def state_dir(event: dict) -> Path:
    key = f"{event.get('session_id', '')}/{event.get('agent_id', '')}"
    return STATE / hashlib.sha256(key.encode("utf-8")).hexdigest()[:32]


def marker(folder: Path, skill: str) -> Path:
    return folder / skill.replace(":", "+")  # ':' est interdit dans un nom de fichier Windows


def record(folder: Path, skill: str) -> None:
    # Un fichier par skill : deux appels paralleles ne s'ecrasent pas.
    if re.fullmatch(r"[a-z0-9-]+(:[a-z0-9-]+)?", skill):
        folder.mkdir(parents=True, exist_ok=True)
        marker(folder, skill).touch()


def available_dir(event: dict) -> Path:
    # Commun a la session et a ses sous-agents.
    return state_dir({"session_id": f"{event.get('session_id', '')}/plugins"})


def plugin_skill_installed(skill: str) -> bool:
    """Skill de plugin : active par le depot ET installe pour ce dossier (ou pour l'utilisateur)."""
    plugin, name = skill.split(":", 1)
    settings = json.loads((ROOT / ".claude" / "settings.json").read_text(encoding="utf-8"))
    installed_file = Path.home() / ".claude" / "plugins" / "installed_plugins.json"
    if not installed_file.is_file():
        return False  # aucun plugin sur cette machine
    installed = json.loads(installed_file.read_text(encoding="utf-8"))["plugins"]
    here = os.path.normcase(str(ROOT.resolve()))
    for key, enabled in settings.get("enabledPlugins", {}).items():
        if not enabled or key.split("@")[0] != plugin:
            continue
        for entry in installed.get(key, []):
            same_project = os.path.normcase(entry.get("projectPath", "")) == here
            if entry.get("scope") == "user" or same_project:
                if (Path(entry["installPath"]) / "skills" / name / "SKILL.md").is_file():
                    return True
    return False


def can_require(event: dict, skill: str) -> bool:
    # Un skill introuvable ne doit jamais etre exige : le refus serait sans issue.
    if ":" in skill:
        return marker(available_dir(event), skill).exists()
    return (ROOT / ".claude" / "skills" / skill / "SKILL.md").is_file()


def is_loaded(folder: Path, skill: str) -> bool:
    return marker(folder, skill).exists() or (folder / skill.split(":")[-1]).exists()


def checkout_relative(file_path: str) -> str | None:
    """Chemin relatif a la copie de travail (depot ou worktree) qui contient le fichier."""
    path = Path(file_path)
    if not path.is_absolute():
        path = ROOT / path
    path = path.resolve()
    for parent in path.parents:
        if (parent / ".git").exists():
            if not (parent / "libs" / "stitch_generation").is_dir():
                return None  # un autre depot : pas concerne
            return path.relative_to(parent).as_posix()
    return None


def skills_for_path(routing: dict, relative: str) -> list[str]:
    # La premiere regle qui correspond l'emporte : les plus precises sont en tete.
    for rule in routing.get("paths", []):
        if any(fnmatch.fnmatch(relative, glob) for glob in rule["globs"]):
            return rule["skills"]
    return []


def files_about_to_be_committed(command: str, cwd: str) -> list[str]:
    # Rattrape les fichiers modifies via le shell, que le controle d'edition ne voit pas.
    queries = [["diff", "--cached", "--name-only"]]
    if re.search(r"\bgit\b[^|;&]*\badd\b|\bcommit\b[^|;&]*\s(-[a-zA-Z]*a[a-zA-Z]*|--all)\b", command):
        queries.append(["diff", "--name-only"])
    names: list[str] = []
    for query in queries:
        done = subprocess.run(["git", "-C", cwd, *query], capture_output=True, text=True, timeout=8)
        names += done.stdout.splitlines()
    return names


def required_skills(routing: dict, event: dict) -> list[str]:
    tool = event.get("tool_name")
    tool_input = event.get("tool_input") or {}
    needed: list[str] = []
    if tool in EDIT_TOOLS:
        target = tool_input.get("file_path") or tool_input.get("notebook_path")
        relative = checkout_relative(target) if target else None
        if relative:
            needed = skills_for_path(routing, relative)
    elif tool in SHELL_TOOLS:
        command = tool_input.get("command", "")
        for rule in routing.get("commands", []):
            if re.search(rule["regex"], command):
                needed += rule["skills"]
        if needed:
            for name in files_about_to_be_committed(command, event.get("cwd") or str(ROOT)):
                needed += skills_for_path(routing, name)
    return list(dict.fromkeys(needed))


def main() -> None:
    event = json.load(sys.stdin)
    name = event.get("hook_event_name")

    if name == "SessionStart":
        source = event.get("source")
        # Apres compaction ou /clear, le contenu des skills n'est plus garanti en contexte.
        if source in ("compact", "clear"):
            for done in state_dir(event).glob("*"):
                done.unlink()
        # Les plugins sont charges au lancement : une session ouverte avant leur installation
        # ne les voit pas, on ne les exige donc pas d'elle.
        elif source in ("startup", "resume"):
            routing = json.loads(ROUTING.read_text(encoding="utf-8"))
            for rule in routing.get("paths", []) + routing.get("commands", []):
                for skill in rule["skills"]:
                    if ":" in skill and plugin_skill_installed(skill):
                        record(available_dir(event), skill)
        return
    if name == "UserPromptSubmit":
        typed = re.match(r"\s*/([a-z0-9-]+(?::[a-z0-9-]+)?)", event.get("prompt", ""))
        if typed:
            record(state_dir(event), typed.group(1))
        return
    if name == "PostToolUse":
        if event.get("tool_name") == "Skill":
            record(state_dir(event), (event.get("tool_input") or {}).get("skill", ""))
        return
    if name != "PreToolUse" or os.environ.get("SKILL_GATE_BYPASS") == "1":
        return

    routing = json.loads(ROUTING.read_text(encoding="utf-8"))
    folder = state_dir(event)
    missing = [
        skill for skill in required_skills(routing, event)
        if can_require(event, skill) and not is_loaded(folder, skill)
    ]
    if missing:
        print(json.dumps({"hookSpecificOutput": {
            "hookEventName": "PreToolUse",
            "permissionDecision": "deny",
            "permissionDecisionReason": (
                "SKILL GATE : charge d'abord avec l'outil Skill : " + ", ".join(missing)
                + ". Applique leurs consignes puis relance la meme action. "
                "Ne contourne pas ce controle (pas d'ecriture via le shell)."
            ),
        }}))


if __name__ == "__main__":
    try:
        main()
    except Exception as error:  # fail-open volontaire
        print(f"skill-gate ignore : {error}", file=sys.stderr)
    sys.exit(0)
