#!/usr/bin/env python3
"""Generate Fallout 4 Scaleform translation tables for Fusion Framework UI."""

import hashlib
import json
import re
import sys
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
SOURCE_FILES = [
    ROOT / "ui/src/client/SettingsHost.cpp",
    ROOT / "ui/src/client/KeybindingsView.cpp",
    ROOT / "ui/src/client/Perf.cpp",
    ROOT / "ui/src/modern/Widgets.cpp",
]
CATALOG = ROOT / "ui/assets/crosshairs/builtin.json"
DICTIONARY = ROOT / "tools/localization/ui-zhhans.json"
OUTPUT = ROOT / "ui/assets/translations"


def key_for(text: str) -> str:
    # Keep in sync with Translations.h's FNV-1a key generation.
    value = 14695981039346656037
    for byte in text.encode("utf-8"):
        value ^= byte
        value = (value * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return f"$FF_{value:016X}"


def main() -> int:
    translations = json.loads(DICTIONARY.read_text(encoding="utf-8"))
    used = set()
    for file in SOURCE_FILES:
        source = file.read_text(encoding="utf-8")
        for call in re.findall(r"localization::Text\((.*?)\)", source, re.DOTALL):
            used.update(re.findall(r'"((?:[^"\\]|\\.)*)"', call))
    labels = {entry["label"] for entry in json.loads(CATALOG.read_text(encoding="utf-8"))["crosshairs"]}
    used.update(label for label in labels if label in translations)
    missing = sorted(used - translations.keys())
    if missing:
        print("Missing Simplified Chinese entries:", file=sys.stderr)
        print("\n".join(missing), file=sys.stderr)
        return 1
    OUTPUT.mkdir(parents=True, exist_ok=True)
    for language, values in (("en", {text: text for text in used}), ("zhhans", translations)):
        lines = [f"{key_for(text)}\t{values[text]}" for text in sorted(used)]
        (OUTPUT / f"FusionFramework_{language}.txt").write_text("\n".join(lines) + "\n", encoding="utf-16")
    print(f"Generated {len(used)} entries in {OUTPUT / 'FusionFramework_en.txt'} and FusionFramework_zhhans.txt")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
