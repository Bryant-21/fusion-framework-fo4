#pragma once

#include <Windows.h>
#include <cstdint>

namespace fusionframework::backup {
struct Label {
    const char* section;
    const char* key;
    const char* text;
};

// One Data/F4SE/Plugins/<id>.toml. The host copies strings on registration.
// The DLL and optional reload callback must remain loaded for the game session.
struct FileV1 {
    std::uint32_t size;
    const char* id;
    const char* displayName;
    const Label* labels;
    std::uint32_t count;
    void (*reload)();
};

enum class Result : std::int32_t { Unavailable = -1, Rejected = 0, Registered = 1 };

inline Result Register(const FileV1& file)
{
    using RegisterFn = Result (*)(const FileV1*);
    const auto module = ::GetModuleHandleW(L"FusionFramework.dll");
    const auto fn = module ? reinterpret_cast<RegisterFn>(::GetProcAddress(module, "FusionFramework_RegisterSettingsBackupV1")) : nullptr;
    return fn ? fn(&file) : Result::Unavailable;
}
}
