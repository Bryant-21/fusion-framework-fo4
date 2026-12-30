# Draw with Fusion UI

Fusion UI is Dear ImGui inside `FusionFramework.dll`. Your plugin draws its windows, settings pages and overlays with
ordinary ImGui calls; the framework brings the cursor, controller and keyboard input, fonts, and the colours and style the
player chose. Players need Fusion Framework installed. You ship only your own DLL and files.

You do not need any of this for an MCM page, or for a plugin made for F4SE Menu Framework. Both work as they are: see
[settings.md](settings.md).

[samples/ExtensionSample](../../samples/ExtensionSample) is a complete plugin. To build it, clone this repository with
`--recurse-submodules` and run `xmake f -P . -p windows -a x64` and `xmake -P .` in its folder.

## Licence

Fusion Framework is GPL-3.0. A plugin that includes our headers or links `FusionFramework.lib` needs a licence that is
compatible with the GPL, and whoever gets the DLL must be able to get its source.

MCM pages and F4SE Menu Framework plugins contain none of our code, so this does not touch them.

## Set up the build

Build with MSVC, C++23 and the `/MD` runtime in every configuration. The calls pass C++ types such as `std::string` to
`FusionFramework.dll`, so a Debug build with `/MDd` does not work.

You also need a CommonLibF4. We build with [Dear-Modding-FO4/commonlibf4](https://github.com/Dear-Modding-FO4/commonlibf4)
and have not tried others.

### xmake

```
git submodule add https://github.com/Bryant-21/fusion-framework-fo4.git extern/fusion-framework-fo4
```

```lua
includes("lib/commonlibf4")                        -- your CommonLibF4
includes("extern/fusion-framework-fo4/xmake.lua")

target("MyPlugin")
    add_rules("commonlibf4.plugin", { name = "MyPlugin", author = "you" })
    add_files("src/*.cpp")
    fusionframework_use()
    fusionui_use()
```

The first build compiles `FusionFramework.dll` to link against it. To skip that, unpack the SDK and set the environment
variable `FUSIONFRAMEWORK_LIBDIR` to its `lib` folder.

### CMake

Download `FusionFramework-SDK-<version>.zip` from the release and unpack it, for example into `extern/`. It is for you, not
for players.

```cmake
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreadedDLL)  # before add_library
include(extern/FusionFramework-SDK/cmake/FusionFramework.cmake)

add_library(MyPlugin SHARED src/main.cpp)
target_link_libraries(MyPlugin PRIVATE CommonLibF4::CommonLibF4 FusionFramework::UI)
```

## Your first window

```cpp
#include "fusionframework/Require.h"
#include "fusionui/Common.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Paths.h"
#include "fusionui/modern/Theme.h"

namespace theme = fusionui::modern::theme;

class MyWindow final : public fusionui::Client {
    void OnContextCreated(const fusionui::FrameContext&) override { theme::LoadFonts(fusionui::AssetDir() / "fonts"); }

    void Draw(const fusionui::FrameContext&) override
    {
        theme::Apply(fusionui::common::UiScale());  // the colours and size the player chose
        ImGui::Begin("My window");
        ImGui::Text("Hello, wasteland");
        if (ImGui::Button("Close") || ImGui::IsKeyPressed(ImGuiKey_Escape)) fusionui::Close(*this);
        ImGui::End();
    }
};
MyWindow window;

F4SE_PLUGIN_LOAD(const F4SE::LoadInterface* f4se)
{
    F4SE::Init(f4se);
    if (!fusionframework::require::Check("My Plugin", {fusionframework::require::kFramework}).empty()) return true;
    if (!fusionui::ImGuiMatches()) return true;
    fusionui::Register(window, {.name = "MyPlugin"});
    return true;
}
```

`fusionui::Open(window)` shows it, from any thread. Options in `fusionui::ClientOptions`:

- `modal = true` (the default) takes the input and shows the cursor. `pausesGame` stops the world as well. The sample has
  one, opened by a button on the Pip-Boy: see [hint-bars.md](hint-bars.md).
- `allowsSaving = true` lets the game save while the window is open; without it the game refuses, as under its own menus.
- `modal = false` is an overlay: it only draws, and the game keeps the input. Open it once at `kGameDataReady`.
- `settings = true` is a page in Fusion Settings: see [settings.md](settings.md).

For widgets to go with the theme, include `fusionui/modern/Widgets.h` (`fusionui::modern::w`).

## Rules

- **Check first.** `require::Check` comes before any other call of ours, and when it returns text you call nothing else. It
  tells the player which version to install. So keep no global object whose constructor is ours.
- **One ImGui.** Compile no ImGui source into your plugin, and use the ImGui headers that come with the SDK or xmake.
  `ImGuiMatches()` is false when you were built with others: draw nothing then, or the game crashes.
- **Threads.** `Draw` runs on the render thread. Read the game on the game thread, hand `Draw` a copy under a lock, and
  change the game through `F4SE::GetTaskInterface()->AddTask`. Do not hold that lock when you call `Open` or `Close`.
- **Button prompts.** Choose which button to show by `fusionui::common::ActiveDevice()`: the player can pin it to the
  controller or the keyboard. Choose what your window does by `FrameContext::device`, the device really in use.
- **Your hotkey** does not reach the game while your window has the input. Read the closing key in `Draw`.
- **Versions.** A plugin runs with the framework version it was built for and every later one with the same first number.

## Your text in the player's language

Ship `Data/F4SE/Plugins/<MyPlugin>_en.txt` and one file per language in Fallout 4's translation format: UTF-16 LE, one
`$Key<tab>Text` per line. The languages are `de`, `es`, `esmx`, `fr`, `it`, `ja`, `ko`, `pl`, `ptbr`, `ru`, `cn` (Traditional
Chinese) and `zhhans` (Simplified Chinese); a missing file or line shows your English. Load them at `kGameDataReady` and look
them up with their English:

```cpp
fusionframework::translations::Load("MyPlugin");
fusionframework::translations::Text("$MyPlugin_Title", "My window");
```

They follow the language picked in Fusion Settings. The sample has all twelve.
