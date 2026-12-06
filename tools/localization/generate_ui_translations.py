#!/usr/bin/env python3
"""Generate Fallout 4 Scaleform tables for Fusion Framework's Simplified Chinese UI."""

import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DICTIONARY = ROOT / "tools/localization/ui-zhhans.json"
SOURCE = ROOT / "ui/src"
OUTPUT = ROOT / "ui/assets/translations"


def key_for(text: str) -> str:
    """Match fusionframework::translations::KeyOf in Translations.h."""
    value = 14695981039346656037
    for byte in text.encode("utf-8"):
        value = ((value ^ byte) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return f"$T_{value:016X}"


def main() -> None:
    translations = json.loads(DICTIONARY.read_text(encoding="utf-8"))
    used = set(translations)
    pattern = re.compile(r'localization::Text\(\s*("(?:\\.|[^"\\])*")')
    for path in SOURCE.rglob("*.cpp"):
        source = path.read_text(encoding="utf-8")
        for match in pattern.finditer(source):
            used.add(json.loads(match.group(1)))
    missing = sorted(used - translations.keys())
    if missing:
        raise SystemExit("Missing Simplified Chinese entries:\n" + "\n".join(missing))

    OUTPUT.mkdir(parents=True, exist_ok=True)
    for language, values in (("en", {text: text for text in used}), ("zhhans", translations)):
        lines = [f"{key_for(text)}\t{values[text]}" for text in sorted(used)]
        (OUTPUT / f"FusionFramework_{language}.txt").write_text("\n".join(lines) + "\n", encoding="utf-16")
    print(f"Generated {len(used)} entries in UTF-16LE translation tables.")


if __name__ == "__main__":
    main()
