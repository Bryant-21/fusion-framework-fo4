#!/usr/bin/env python3
"""Create the small CJK fallback font used by Fusion Framework's UI."""

import argparse
from pathlib import Path

from fontTools import subset
from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont


ROOT = Path(__file__).resolve().parents[2]
GB2312_GLYPHS = set()
for lead in range(0xA1, 0xF8):
    for trail in range(0xA1, 0xFF):
        try:
            GB2312_GLYPHS.add(ord(bytes((lead, trail)).decode("gb2312")))
        except UnicodeDecodeError:
            pass
RUNTIME_GLYPHS = set(range(0x3000, 0x3040)) | GB2312_GLYPHS | set(range(0xFF00, 0xFFEF))


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("source_font", type=Path, help="Noto Sans SC variable TTF")
    args = parser.parse_args()
    table = ROOT / "ui/assets/translations/FusionFramework_zhhans.txt"
    text = table.read_text(encoding="utf-16")
    for suffix, weight, style in (("", 400, "Regular"), ("-Bold", 700, "Bold")):
        options = subset.Options()
        options.name_IDs = [0, 1, 2, 3, 4, 5, 6, 16, 17]
        options.name_legacy = True
        options.layout_features = ["*"]
        font = TTFont(args.source_font)
        if "fvar" in font:
            instantiateVariableFont(font, {"wght": weight}, inplace=True)
        subsetter = subset.Subsetter(options=options)
        subsetter.populate(text=text, unicodes=RUNTIME_GLYPHS)
        subsetter.subset(font)
        names = font["name"]
        family = f"Fusion UI CJK {style}"
        postscript = f"FusionUICJK-{style}"
        replacements = {1: "Fusion UI CJK", 2: style, 4: family, 6: postscript,
                        16: "Fusion UI CJK", 17: style}
        for record in names.names:
            if record.nameID in replacements:
                record.string = replacements[record.nameID].encode(record.getEncoding())
        output = ROOT / "ui/assets/fonts" / f"FusionUI-CJK{suffix}.ttf"
        output.parent.mkdir(parents=True, exist_ok=True)
        font.save(output)
        cmap = set().union(*(set(table.cmap) for table in font["cmap"].tables))
        required = GB2312_GLYPHS | {ord(char) for char in text if ord(char) > 0x20}
        missing = sorted(required - cmap)
        if missing:
            raise SystemExit(f"{output.name} is missing {len(missing)} required glyphs: " +
                             ", ".join(f"U+{code:04X}" for code in missing[:24]))
        print(f"Wrote {output} ({output.stat().st_size:,} bytes; weight {weight})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
