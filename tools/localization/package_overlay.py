#!/usr/bin/env python3
"""Package the built Chinese UI overlay without copying the rest of the mod."""

from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile


ROOT = Path(__file__).resolve().parents[2]
OUTPUT = ROOT / "build/FusionFramework-zhhans-overlay-r12-20261202.zip"
FILES = {
    ROOT / "F4SE/Plugins/FusionFramework.dll": "F4SE/Plugins/FusionFramework.dll",
    ROOT / "F4SE/Plugins/FusionFramework_en.txt": "F4SE/Plugins/FusionFramework_en.txt",
    ROOT / "F4SE/Plugins/FusionFramework_zhhans.txt": "F4SE/Plugins/FusionFramework_zhhans.txt",
    ROOT / "ui/assets/fonts/FusionUI-CJK.ttf": "F4SE/Plugins/FusionUI/fonts/FusionUI-CJK.ttf",
    ROOT / "ui/assets/fonts/FusionUI-CJK-Bold.ttf": "F4SE/Plugins/FusionUI/fonts/FusionUI-CJK-Bold.ttf",
    ROOT / "ui/assets/fonts/NotoSansSC-OFL.txt": "F4SE/Plugins/FusionUI/fonts/NotoSansSC-OFL.txt",
}
README = """Fusion Framework 简体中文界面覆盖包

安装：将压缩包内的 F4SE 文件夹合并到原版 Mod 根目录；提示覆盖时，仅替换包内列出的对应文件。
卸载：恢复原版 FusionFramework.dll，并删除 FusionFramework_en.txt、FusionFramework_zhhans.txt 和 FusionUI/fonts/FusionUI-CJK*.ttf。
启用：将 DLL 和资源覆盖安装后启动游戏，打开 Fusion Settings 右上角齿轮，在 Language 下选择“简体中文”。设置会立即生效并保存到 `Data/F4SE/Plugins/FusionFramework.toml`；也可选择“跟随游戏语言”或“English”。无需修改 Fallout 4 的游戏语言。

说明：这不是纯翻译资源包。原版 DLL 不包含本包所需的语言即时切换、查表和中文字形加载代码，因此必须替换 DLL，并附带英文键表、简体中文表以及覆盖通用汉字的常规/粗体 CJK 字体。此包只覆盖 DLL 与上述资源，不含 PDB。

本地来源基线：上游 fe216f4d0f74351aef29d99f1d30dc372e4063ac
构建：XMake 3.1.1、Visual Studio 2022 / MSVC 14.44、Windows SDK 10.0.26100
状态：已编译；尚未在游戏内验证。
字体许可：SIL Open Font License 1.1，见包内 NotoSansSC-OFL.txt。
"""


def main() -> int:
    missing = [str(path) for path in FILES if not path.is_file()]
    if missing:
        raise SystemExit("Missing package inputs:\n" + "\n".join(missing))
    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    if OUTPUT.exists():
        raise SystemExit(f"Refusing to overwrite existing package: {OUTPUT}")
    with ZipFile(OUTPUT, "x", compression=ZIP_DEFLATED, compresslevel=9) as archive:
        for source, destination in FILES.items():
            archive.write(source, destination)
        archive.writestr("安装说明.txt", README.encode("utf-8-sig"))
    print(f"Created {OUTPUT} ({OUTPUT.stat().st_size:,} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
