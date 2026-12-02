#!/usr/bin/env python3
"""Create the small CJK fallback font used by Fusion Framework's UI."""

import argparse
from pathlib import Path

from fontTools import subset
from fontTools.ttLib import TTFont


ROOT = Path(__file__).resolve().parents[2]


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("source_font", type=Path, help="Noto Sans SC variable TTF")
    args = parser.parse_args()
    table = ROOT / "ui/assets/translations/FusionFramework_zhhans.txt"
    text = table.read_text(encoding="utf-16")
    options = subset.Options()
    options.name_IDs = [0, 1, 2, 3, 4, 5, 6, 16, 17]
    options.name_legacy = True
    options.layout_features = ["*"]
    font = TTFont(args.source_font)
    subsetter = subset.Subsetter(options=options)
    subsetter.populate(text=text)
    subsetter.subset(font)
    names = font["name"]
    replacements = {1: "Fusion UI CJK", 2: "Regular", 4: "Fusion UI CJK Regular", 6: "FusionUICJK-Regular",
                    16: "Fusion UI CJK", 17: "Regular"}
    for record in names.names:
        if record.nameID in replacements:
            record.string = replacements[record.nameID].encode(record.getEncoding())
    output = ROOT / "ui/assets/fonts/FusionUI-CJK.ttf"
    output.parent.mkdir(parents=True, exist_ok=True)
    font.save(output)
    print(f"Wrote {output} ({output.stat().st_size:,} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
