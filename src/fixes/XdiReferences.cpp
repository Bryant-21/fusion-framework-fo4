#include "fusionframework/Game.h"

#include "XdiReferences.h"

#include <Windows.h>

// docs/fixes/xdi-references.md
namespace fusionfixes::xdireferences {
namespace {
// XDI 1.3.4, the only build for 1.10.163. Its six handle lookups go through this pointer.
constexpr std::uint32_t kBuild = 0x5DEB3139;
constexpr std::size_t kLookupPointer = 0x5F390;

// XDI looks the speaker up once per dialogue line and never gives the counted reference back. The game's counter holds
// 1023: a topic with more lines wraps it, and the game deletes the person who is talking. XDI uses the reference at once and
// the speaker is in a loaded scene, so it needs no count (XDI 1.4.4 drops it as well).
bool LookUp(const RE::ObjectRefHandle& handle, RE::TESObjectREFR*& reference)
{
    const auto held = handle.get();
    reference = held.get();
    return held != nullptr;
}
}

void Install()
{
    const auto xdi = reinterpret_cast<std::uintptr_t>(::GetModuleHandleW(L"XDI.dll"));
    if (!xdi) return;
    const auto* header = reinterpret_cast<const IMAGE_NT_HEADERS*>(xdi + reinterpret_cast<const IMAGE_DOS_HEADER*>(xdi)->e_lfanew);
    if (header->FileHeader.TimeDateStamp != kBuild) return;
    *reinterpret_cast<decltype(&LookUp)*>(xdi + kLookupPointer) = &LookUp;
    spdlog::info("xdi references: XDI 1.3.4 no longer keeps a reference to the speaker for every dialogue line");
}
}
