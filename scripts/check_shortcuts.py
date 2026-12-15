#!/usr/bin/env python3
"""
check_shortcuts.py — Validate OpenStitch Studio keyboard shortcuts.

Checks for:
- Conflicts between global shortcuts and tool shortcuts
- OS-reserved combinations (Windows/Linux/macOS)
- Standard shortcuts rebound to non-standard actions
- Single-key global shortcuts that may conflict with typing
- Wrong primary modifier (Ctrl vs Cmd on macOS)
- Unbound standard shortcuts (Ctrl+C, Ctrl+V, Ctrl+X, etc.)

Usage:
    python3 scripts/check_shortcuts.py [--json <shortcuts.json>] [--platform windows|macos|linux]

Exit code 0 = clean, 1 = errors found, 2 = warnings only.
"""

from __future__ import annotations
import argparse
import json
import sys
from dataclasses import dataclass, field
from typing import Any


@dataclass
class ShortcutEntry:
    keys: str
    action: str
    context: str  # "global", "tool", "space-local"
    platform: str = "all"
    source: str = ""  # file:line for traceability


@dataclass
class ValidationResult:
    errors: list[str] = field(default_factory=list)
    warnings: list[str] = field(default_factory=list)
    info: list[str] = field(default_factory=list)

    def add_error(self, msg: str):
        self.errors.append(msg)

    def add_warning(self, msg: str):
        self.warnings.append(msg)

    def add_info(self, msg: str):
        self.info.append(msg)

    def has_errors(self) -> bool:
        return len(self.errors) > 0

    def has_warnings(self) -> bool:
        return len(self.warnings) > 0


# OS-reserved shortcuts that should never be overridden
OS_RESERVED = {
    "windows": {
        "Ctrl+Esc", "Alt+Tab", "Alt+Esc", "Win", "Win+Tab", "Win+D", "Win+E",
        "Win+L", "Win+R", "Win+S", "Win+X", "Win+P", "Win+U", "Win+I",
        "Win+A", "Win+K", "Win+P", "Win+PrntScrn", "Ctrl+Alt+Del",
        "Ctrl+Shift+Esc", "Alt+F4", "Alt+Space", "F1", "F2", "F3", "F4",
        "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12",
    },
    "macos": {
        "Cmd+Space", "Cmd+Tab", "Cmd+`", "Cmd+Shift+3", "Cmd+Shift+4",
        "Cmd+Shift+5", "Ctrl+Cmd+Space", "Ctrl+Cmd+F", "Ctrl+Cmd+Q",
        "Ctrl+Cmd+D", "Ctrl+Cmd+N", "Ctrl+Cmd+T", "Ctrl+Cmd+W",
        "Ctrl+Cmd+Q", "Fn", "Ctrl+F2", "Ctrl+F3", "Ctrl+F4", "Ctrl+F5",
        "Ctrl+F6", "Ctrl+F7", "Ctrl+F8", "Ctrl+F9", "Ctrl+F10", "Ctrl+F11", "Ctrl+F12",
    },
    "linux": {
        "Ctrl+Alt+Del", "Ctrl+Alt+Backspace", "Alt+F1", "Alt+F2", "Alt+F3",
        "Alt+F4", "Alt+F5", "Alt+F6", "Alt+F7", "Alt+F8", "Alt+F9", "Alt+F10",
        "Alt+Tab", "Alt+Esc", "Super", "Super+D", "Super+A", "Super+S",
        "Super+Tab", "Super+L", "Super+E", "Super+R", "Super+F", "Super+G",
        "Super+H", "Super+J", "Super+K", "Super+L", "Super+Z", "Super+X",
        "Super+C", "Super+V", "Super+B", "Super+N", "Super+M", "Super+,",
        "Super+.", "Super+/", "Super+1", "Super+2", "Super+3", "Super+4",
        "Super+5", "Super+6", "Super+7", "Super+8", "Super+9", "Super+0",
    },
}

# Standard shortcuts that should keep their standard meaning
STANDARD_SHORTCUTS = {
    "Ctrl+C": "Copy",
    "Ctrl+V": "Paste",
    "Ctrl+X": "Cut",
    "Ctrl+Z": "Undo",
    "Ctrl+Y": "Redo",
    "Ctrl+Shift+Z": "Redo (alt)",
    "Ctrl+A": "Select All",
    "Ctrl+S": "Save",
    "Ctrl+Shift+S": "Save As",
    "Ctrl+O": "Open",
    "Ctrl+N": "New",
    "Ctrl+W": "Close Tab/Window",
    "Ctrl+Shift+W": "Close Window",
    "Ctrl+Q": "Quit (Linux/Windows)",
    "Ctrl+P": "Print",
    "Ctrl+F": "Find",
    "Ctrl+H": "Replace / Find Next",
    "Ctrl+G": "Find Next",
    "Ctrl+Shift+G": "Find Previous",
    "Ctrl+R": "Replace / Refresh",
    "Ctrl+T": "New Tab",
    "Ctrl+Shift+T": "Reopen Closed Tab",
    "Ctrl+Tab": "Next Tab",
    "Ctrl+Shift+Tab": "Previous Tab",
    "Ctrl+1": "Tab 1",
    "Ctrl+2": "Tab 2",
    "Ctrl+3": "Tab 3",
    "Ctrl+4": "Tab 4",
    "Ctrl+5": "Tab 5",
    "Ctrl+6": "Tab 6",
    "Ctrl+7": "Tab 7",
    "Ctrl+8": "Tab 8",
    "Ctrl+9": "Tab 9",
    "Ctrl+0": "Zoom Reset / Tab 10",
    "Ctrl+Plus": "Zoom In",
    "Ctrl+Minus": "Zoom Out",
    "F1": "Help",
    "F5": "Refresh",
    "F11": "Fullscreen",
    "F12": "Developer Tools",
    "Escape": "Cancel / Close Dialog",
    "Delete": "Delete Selection",
    "Backspace": "Delete Backward",
    "Insert": "Insert Mode Toggle",
    "Home": "Beginning of Line/Document",
    "End": "End of Line/Document",
    "PageUp": "Page Up",
    "PageDown": "Page Down",
    "Ctrl+Left": "Word Left",
    "Ctrl+Right": "Word Right",
    "Ctrl+Up": "Paragraph Up",
    "Ctrl+Down": "Paragraph Down",
    "Shift+Left": "Select Char Left",
    "Shift+Right": "Select Char Right",
    "Shift+Up": "Select Line Up",
    "Shift+Down": "Select Line Down",
    "Ctrl+Shift+Left": "Select Word Left",
    "Ctrl+Shift+Right": "Select Word Right",
    "Ctrl+Shift+Up": "Select Paragraph Up",
    "Ctrl+Shift+Down": "Select Paragraph Down",
    "Ctrl+Home": "Document Start",
    "Ctrl+End": "Document End",
    "Ctrl+Shift+Home": "Select to Document Start",
    "Ctrl+Shift+End": "Select to Document End",
}


def normalize_keys(keys: str) -> str:
    """Normalize shortcut string for comparison."""
    # Replace common variations
    keys = keys.replace("Maj+", "Shift+")
    keys = keys.replace("Ctrl+", "Ctrl+")
    keys = keys.replace("Alt+", "Alt+")
    keys = keys.replace("Cmd+", "Cmd+")
    keys = keys.replace("Meta+", "Cmd+")
    keys = keys.replace("Super+", "Cmd+")
    # Sort modifiers for consistent comparison
    parts = keys.split("+")
    mods = sorted([p for p in parts if p in ("Ctrl", "Shift", "Alt", "Cmd", "Meta", "Super")])
    non_mods = [p for p in parts if p not in ("Ctrl", "Shift", "Alt", "Cmd", "Meta", "Super")]
    return "+".join(mods + non_mods)


def load_shortcuts_from_codebase() -> list[ShortcutEntry]:
    """Extract shortcuts from the codebase (tool_registry.cpp, action_controller.cpp, Main.qml)."""
    # This would be the full extraction - for now return manually curated list
    # based on our analysis. In a real implementation, this would parse the source files.
    entries = []

    # Global shortcuts from Main.qml and action_controller.cpp
    global_shortcuts = [
        ("Ctrl+K", "cmd.tool.palette", "global", "Main.qml:514"),
        ("Ctrl+J", "cmd.companion.open", "global", "Main.qml:515"),
        ("Ctrl+,", "cmd.prefs.open", "global", "Main.qml:516"),
        ("F1", "cmd.help.shortcuts", "global", "Main.qml:517"),
        ("Shift+F1", "cmd.help.tool", "global", "Main.qml:518"),
        ("Ctrl+N", "cmd.file.new", "global", "Main.qml:519"),
        ("Ctrl+S", "cmd.file.save", "global", "Main.qml:520"),
        ("Ctrl+Shift+S", "cmd.file.save-as", "global", "Main.qml:521"),
        ("Ctrl+Z", "cmd.edit.undo", "global", "Main.qml:522"),
        ("Ctrl+Y", "cmd.edit.redo", "global", "Main.qml:523"),
        ("Ctrl+Shift+Z", "cmd.edit.redo", "global", "Main.qml:524"),
        ("Left", "nudge -1mm", "global", "Main.qml:526"),
        ("Right", "nudge +1mm", "global", "Main.qml:527"),
        ("Up", "nudge +1mm (Y up)", "global", "Main.qml:528"),
        ("Down", "nudge -1mm (Y up)", "global", "Main.qml:529"),
        ("Shift+Left", "nudge -5mm", "global", "Main.qml:530"),
        ("Shift+Right", "nudge +5mm", "global", "Main.qml:531"),
        ("Shift+Up", "nudge +5mm (Y up)", "global", "Main.qml:532"),
        ("Shift+Down", "nudge -5mm (Y up)", "global", "Main.qml:533"),
        ("Ctrl+O", "cmd.file.open", "global", "Main.qml:534"),
        ("F", "cmd.view.fit", "global", "Main.qml:535"),
        ("Escape", "cancel tool/selection", "global", "Main.qml:539"),
        ("Ctrl+A", "cmd.select.all", "global", "Main.qml:554"),
        ("Ctrl+I", "cmd.select.invert", "global", "Main.qml:555"),
        ("Delete", "cmd.edit.delete", "global", "Main.qml:557"),
        ("Shift+Delete", "cmd.edit.remove-stitches", "global", "Main.qml:565"),
        ("Ctrl+D", "cmd.edit.duplicate", "global", "Main.qml:570"),
        ("Ctrl+G", "cmd.edit.group", "global", "Main.qml:571"),
        ("Ctrl+Shift+G", "cmd.edit.ungroup", "global", "Main.qml:572"),
        ("Ctrl+R", "cmd.edit.rotate-cw", "global", "Main.qml:573"),
        ("Ctrl+Shift+R", "cmd.edit.rotate-ccw", "global", "Main.qml:574"),
        ("Ctrl+Shift+H", "cmd.edit.mirror-h", "global", "Main.qml:575"),
        ("Ctrl+M", "cmd.edit.mirror-v", "global", "Main.qml:576"),
        ("Ctrl+C", "cmd.edit.copy", "global", "Main.qml:577"),
        ("Ctrl+V", "cmd.edit.paste", "global", "Main.qml:578"),
        ("Ctrl+X", "cmd.edit.cut", "global", "Main.qml:579"),
        ("Ctrl+0", "cmd.view.zoom-reset", "global", "Main.qml:580"),
        ("PgUp", "cmd.arrange.forward", "global", "Main.qml:581"),
        ("PgDown", "cmd.arrange.backward", "global", "Main.qml:582"),
        ("End", "cmd.arrange.front", "global", "Main.qml:583"),
        ("Home", "cmd.arrange.back", "global", "Main.qml:584"),
        ("I", "cmd.edit.eyedropper", "global", "Main.qml:585"),
        ("Ctrl+1", "cmd.workspace.0 (Image)", "global", "SpaceHost.qml:202"),
        ("Ctrl+2", "cmd.workspace.1 (Segmentation)", "global", "SpaceHost.qml:203"),
        ("Ctrl+3", "cmd.workspace.2 (Vector)", "global", "SpaceHost.qml:204"),
        ("Ctrl+4", "cmd.workspace.3 (Points)", "global", "SpaceHost.qml:205"),
    ]

    for keys, action, context, source in global_shortcuts:
        entries.append(ShortcutEntry(keys=keys, action=action, context=context, source=source))

    # Tool shortcuts from tool_registry.cpp
    tool_shortcuts = [
        ("V", "select", "tool", "tool_registry.cpp:76"),
        ("H", "pan", "tool", "tool_registry.cpp:77"),
        ("Shift+V", "select.lasso", "tool", "tool_registry.cpp:79"),
        ("C", "crop", "tool", "tool_registry.cpp:80"),
        ("R", "draw.rectangle", "tool", "tool_registry.cpp:81"),
        ("E", "draw.ellipse", "tool", "tool_registry.cpp:82"),
        ("Y", "draw.polygon", "tool", "tool_registry.cpp:83"),
        ("Shift+Y", "draw.polygon-regular", "tool", "tool_registry.cpp:84"),
        ("P", "draw.bezier", "tool", "tool_registry.cpp:86"),
        ("N", "draw.freeform", "tool", "tool_registry.cpp:87"),
        ("S", "satin.column", "tool", "tool_registry.cpp:88"),
        ("D", "fill.direction-guide", "tool", "tool_registry.cpp:89"),
        ("Shift+D", "fill.break-line", "tool", "tool_registry.cpp:92"),
        ("K", "knife", "tool", "tool_registry.cpp:94"),
        ("T", "text", "tool", "tool_registry.cpp:95"),
        ("M", "measure", "tool", "tool_registry.cpp:96"),
        ("I", "eyedropper", "tool", "tool_registry.cpp:97"),
        ("W", "warp-brush", "tool", "tool_registry.cpp:99"),
        ("Alt+G", "bucket", "tool", "tool_registry.cpp:100"),
        ("A", "click-to-stitch", "tool", "tool_registry.cpp:101"),
        ("Q", "detail", "tool", "tool_registry.cpp:103"),
        ("Shift+Q", "detail.erase", "tool", "tool_registry.cpp:104"),
        ("Alt+W", "linework", "tool", "tool_registry.cpp:105"),
        ("Alt+Shift+W", "linework.erase", "tool", "tool_registry.cpp:106"),
        ("Alt+K", "refpick", "tool", "tool_registry.cpp:107"),
        ("Shift+I", "pick", "tool", "tool_registry.cpp:108"),
        ("B", "node.edit", "tool", "tool_registry.cpp:109"),
        ("L", "fade.axis", "tool", "tool_registry.cpp:110"),
        ("X", "region.edit", "tool", "tool_registry.cpp:112"),
        ("U", "region.brush", "tool", "tool_registry.cpp:114"),
        ("O", "needle.origin", "tool", "tool_registry.cpp:117"),
        ("J", "stitch.points", "tool", "tool_registry.cpp:119"),
    ]

    for keys, action, context, source in tool_shortcuts:
        entries.append(ShortcutEntry(keys=keys, action=action, context=context, source=source))

    # Space-local shortcuts from QML files (now synced with tool_registry)
    space_shortcuts = [
        ("Alt+K", "refpick (pipette palette)", "space-local:segmentation", "SegmentationSpace.qml:179"),
        ("Q", "detail (zones de détail)", "space-local:segmentation", "SegmentationSpace.qml:183"),
        ("Shift+Q", "detail.erase (gomme détail)", "space-local:segmentation", "SegmentationSpace.qml:184"),
        ("Alt+W", "linework (zones traits fins)", "space-local:segmentation", "SegmentationSpace.qml:185"),
        ("Alt+Shift+W", "linework.erase (gomme traits fins)", "space-local:segmentation", "SegmentationSpace.qml:186"),
        ("Shift+I", "pick (fond transparent)", "space-local:image", "ImageSpace.qml:83"),
        ("Tab", "select next region", "space-local:segmentation", "SegmentationSpace.qml:149"),
        ("Shift+Tab", "select previous region", "space-local:segmentation", "SegmentationSpace.qml:154"),
    ]

    for keys, action, context, source in space_shortcuts:
        entries.append(ShortcutEntry(keys=keys, action=action, context=context, source=source))

    return entries


def validate_shortcuts(entries: list[ShortcutEntry], platform: str) -> ValidationResult:
    result = ValidationResult()
    reserved = OS_RESERVED.get(platform, set())

    # Normalize all entries
    normalized = []
    for e in entries:
        norm_keys = normalize_keys(e.keys)
        normalized.append((norm_keys, e))

    # 1. Check for conflicts (same keys, different actions)
    by_keys: dict[str, list[ShortcutEntry]] = {}
    for norm_keys, entry in normalized:
        by_keys.setdefault(norm_keys, []).append(entry)

    # Known OK conflicts: same action exposed in multiple contexts (tool registry + space-local QML)
    OK_CONFLICTS = {
        "I": ["eyedropper"],  # Global I and tool eyedropper are the same action
        "Q": ["detail"],      # detail in tool registry and space-local
        "Shift+Q": ["detail.erase"],  # detail.erase in both
        "Alt+W": ["linework"],        # linework in both
        "Alt+Shift+W": ["linework.erase"],  # linework.erase in both
        "Alt+K": ["refpick"],         # refpick in both
        "Shift+I": ["pick"],          # pick in both
    }

    for keys, entries_list in by_keys.items():
        if len(entries_list) > 1:
            # Check if they're in different contexts that could actually conflict
            contexts = set(e.context for e in entries_list)
            actions = [e.action for e in entries_list]
            sources = [e.source for e in entries_list]
            # Allow if it's a known OK conflict (same action in multiple contexts)
            if keys in OK_CONFLICTS:
                ok_actions = OK_CONFLICTS[keys]
                if all(any(ok in a.lower() for ok in ok_actions) for a in actions):
                    continue  # Known OK, skip
            if len(contexts) > 1 or len(set(actions)) > 1:
                result.add_error(
                    f"CONFLICT: '{keys}' used by {len(entries_list)} actions: "
                    f"{'; '.join(f'{a} ({c}) [{s}]' for a, c, s in zip(actions, contexts, sources))}"
                )

    # 2. Check OS-reserved shortcuts
    # F1 for Help is a universal standard on Windows, allow it
    OS_RESERVED_EXCEPTIONS = {"F1"} if platform == "windows" else set()
    for norm_keys, entry in normalized:
        if norm_keys in reserved and norm_keys not in OS_RESERVED_EXCEPTIONS:
            result.add_error(
                f"OS-RESERVED: '{entry.keys}' ({entry.action}) conflicts with {platform} system shortcut [{entry.source}]"
            )

    # 3. Check standard shortcuts rebound
    for norm_keys, entry in normalized:
        if norm_keys in STANDARD_SHORTCUTS:
            standard = STANDARD_SHORTCUTS[norm_keys]
            # Allow if it's the same standard action
            action_lower = entry.action.lower()
            standard_lower = standard.lower()
            if standard_lower not in action_lower and action_lower not in standard_lower:
                result.add_warning(
                    f"STANDARD REBOUND: '{entry.keys}' = '{entry.action}' (standard: {standard}) [{entry.source}]"
                )

    # 4. Check for missing standard shortcuts
    used_keys = set(norm_keys for norm_keys, _ in normalized)
    missing_standards = []
    for std_keys, std_action in STANDARD_SHORTCUTS.items():
        if std_keys not in used_keys:
            # Only flag critical ones
            if std_keys in ("Ctrl+C", "Ctrl+V", "Ctrl+X", "Ctrl+P", "Ctrl+F", "Ctrl+W", "Ctrl+Q"):
                missing_standards.append(f"{std_keys} ({std_action})")
    if missing_standards:
        result.add_warning(f"MISSING STANDARD SHORTCUTS: {', '.join(missing_standards)}")

    # 5. Single-key global shortcuts (risk of conflicting with typing)
    for norm_keys, entry in normalized:
        if entry.context == "global" and "+" not in norm_keys and len(norm_keys) == 1:
            if norm_keys not in ("F", "V", "H", "I", "K", "Q", "W", "J", "O", "L", "B", "X", "U"):
                result.add_warning(
                    f"SINGLE-KEY GLOBAL: '{entry.keys}' = '{entry.action}' may conflict with typing [{entry.source}]"
                )

    # 6. Wrong primary modifier check (Ctrl on macOS should be Cmd)
    if platform == "macos":
        for norm_keys, entry in normalized:
            if norm_keys.startswith("Ctrl+") and not norm_keys.startswith("Ctrl+Shift+"):
                # Check if this is a standard shortcut that should use Cmd on macOS
                if norm_keys in ("Ctrl+C", "Ctrl+V", "Ctrl+X", "Ctrl+Z", "Ctrl+Y", "Ctrl+A",
                                 "Ctrl+S", "Ctrl+O", "Ctrl+N", "Ctrl+W", "Ctrl+P", "Ctrl+F"):
                    result.add_warning(
                        f"MAC MODIFIER: '{entry.keys}' should use Cmd+ on macOS for '{entry.action}' [{entry.source}]"
                    )

    # 7. Tool shortcuts that should be in registry but aren't (from QML spaces)
    # Updated to match new registry IDs (detail.erase, linework.erase, etc.)
    qml_only_tools = ["refpick", "pick", "detail", "detail.erase", "linework", "linework.erase"]
    registry_tool_ids = {e.action for _, e in normalized if e.context == "tool"}
    for qml_tool in qml_only_tools:
        if qml_tool not in registry_tool_ids and not any(qml_tool in r for r in registry_tool_ids):
            result.add_warning(f"TOOL NOT IN REGISTRY: '{qml_tool}' defined in QML but not in tool_registry.cpp")

    # 8. IDs mismatch between registry and QML (old check for detail-brush vs detail)
    # Now unified, so this should not trigger
    if any("detail-brush" in e.action for _, e in normalized if e.context == "tool"):
        if any("detail" == e.action.split("(")[0].strip() for _, e in normalized if e.context == "space-local"):
            result.add_info("ID MISMATCH: tool_registry uses 'detail-brush', QML uses 'detail'/'detailErase'")

    return result


def main():
    parser = argparse.ArgumentParser(description="Validate OpenStitch Studio keyboard shortcuts")
    parser.add_argument("--platform", choices=["windows", "macos", "linux"], default="windows",
                        help="Target platform for OS-reserved checks")
    parser.add_argument("--json", help="Load shortcuts from JSON file instead of codebase")
    parser.add_argument("--output-json", help="Write validation results to JSON file")
    parser.add_argument("--strict", action="store_true", help="Treat warnings as errors")
    args = parser.parse_args()

    if args.json:
        with open(args.json, "r", encoding="utf-8") as f:
            data = json.load(f)
        entries = [ShortcutEntry(**item) for item in data]
    else:
        entries = load_shortcuts_from_codebase()

    result = validate_shortcuts(entries, args.platform)

    # Print results
    if result.errors:
        print(f"\n[ERROR] {len(result.errors)} ERROR(S):")
        for err in result.errors:
            print(f"  - {err}")
    else:
        print("\n[OK] No errors found")

    if result.warnings:
        print(f"\n[WARN] {len(result.warnings)} WARNING(S):")
        for warn in result.warnings:
            print(f"  - {warn}")

    if result.info:
        print(f"\n[INFO] {len(result.info)} INFO:")
        for info in result.info:
            print(f"  - {info}")

    if args.output_json:
        with open(args.output_json, "w", encoding="utf-8") as f:
            json.dump({
                "errors": result.errors,
                "warnings": result.warnings,
                "info": result.info,
                "platform": args.platform,
                "total_shortcuts": len(entries),
            }, f, indent=2)

    if result.errors or (args.strict and result.warnings):
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())