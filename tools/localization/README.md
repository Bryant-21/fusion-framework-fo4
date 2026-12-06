# Simplified Chinese UI translations

`ui-zhhans.json` is the reviewable source for Fusion Framework's Simplified Chinese UI wording.
Run `python tools/localization/generate_ui_translations.py` to regenerate the UTF-16LE Scaleform tables.
The existing XMake install rule places `FusionFramework_*.txt` in `Data/F4SE/Plugins`, where Fusion Framework discovers language tables.

This table covers Fusion Framework's own UI and known dynamic labels. Other plugins provide their own `<Plugin>_zhhans.txt` tables; this translation does not rewrite their text.
