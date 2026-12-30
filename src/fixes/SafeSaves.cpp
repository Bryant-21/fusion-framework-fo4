#include "fusionframework/Game.h"

#include "../GameIDs.h"
#include "PatchRuntime.h"
#include "SafeSaves.h"
#include "SafeSavesRules.h"

#include "fusionframework/Translations.h"

#include <RE/B/BSFile.h>

#include <algorithm>
#include <atomic>

namespace fusionfixes::safesaves {
    namespace {
        namespace ids = fusionframework::ids::SafeSaves;

        constexpr std::string_view kWriteFeature = "save write check";
        constexpr std::string_view kLoadFeature = "cut-off saves";

        // mov [rsp+20h],r9d; mov [rsp+18h],r8d; push rbp; push rbx; push rsi; push rdi; push r13
        constexpr std::array<std::uint8_t, 16> kSaveGameOnMemory{ 0x44, 0x89, 0x4C, 0x24, 0x20, 0x44, 0x89, 0x44, 0x24, 0x18, 0x55, 0x53, 0x56, 0x57, 0x41, 0x55 };
        // mov [rsp+20h],r9d; mov [rsp+18h],r8d; mov [rsp+10h],rdx
        constexpr std::array<std::uint8_t, 15> kDoLoadGame{ 0x44, 0x89, 0x4C, 0x24, 0x20, 0x44, 0x89, 0x44, 0x24, 0x18, 0x48, 0x89, 0x54, 0x24, 0x10 };
        // push rbx; sub rsp,20h; cmp byte [rcx+65h],0; mov rbx,rcx; je; mov al,1; add rsp,20h; pop rbx; ret
        constexpr std::array<std::uint8_t, 23> kIsCorrupt{ 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x80, 0x79, 0x65, 0x00, 0x48, 0x8B, 0xD9, 0x74, 0x08, 0xB0, 0x01, 0x48, 0x83, 0xC4, 0x20, 0x5B, 0xC3 };

        std::array<std::uintptr_t, 1> g_save{};
        std::array<std::uintptr_t, 2> g_load{};

        template <class Result, class... Args>
        Result Call(const REL::VariantID& a_id, Args... a_args)
        {
            return REL::Relocation<Result (*)(Args...)>{ a_id }(a_args...);
        }

        class DismissCallback final : public RE::IMessageBoxCallback {
        public:
            void operator()(std::uint8_t) override {}
        };

        void Tell(const std::string& a_text)
        {
            if (auto* manager = RE::MessageMenuManager::GetSingleton())
                manager->Create("", a_text.c_str(), new DismissCallback, RE::WARNING_TYPES::kDefault, "$OK");
        }

        std::string FullPath(RE::BGSSaveLoadManager* a_manager, const char* a_name, bool a_temporary)
        {
            char path[MAX_PATH]{};
            Call<void>(ids::GetFullPath, a_manager, a_name, path, a_temporary);
            return path;
        }

        // Windows says that there is no such file. Any other failure, as from a drive that is gone, does not count.
        bool Absent(const std::string& a_path)
        {
            return ::GetFileAttributesA(a_path.c_str()) == INVALID_FILE_ATTRIBUTES && ::GetLastError() == ERROR_FILE_NOT_FOUND;
        }

        struct File {
            explicit File(const std::string& a_path) :
                handle(::CreateFileA(a_path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr))
            {
                if (LARGE_INTEGER bytes{}; handle != INVALID_HANDLE_VALUE && ::GetFileSizeEx(handle, &bytes))
                    size = static_cast<std::uint64_t>(bytes.QuadPart);
            }
            ~File()
            {
                if (handle != INVALID_HANDLE_VALUE)
                    ::CloseHandle(handle);
            }
            File(const File&) = delete;
            File& operator=(const File&) = delete;

            bool operator()(std::uint64_t a_offset, void* a_to, std::size_t a_size) const
            {
                if (a_offset > size || a_size > size - a_offset)
                    return false;
                OVERLAPPED at{};
                at.Offset = static_cast<DWORD>(a_offset);
                at.OffsetHigh = static_cast<DWORD>(a_offset >> 32);
                DWORD read = 0;
                if (::ReadFile(handle, a_to, static_cast<DWORD>(a_size), &read, &at) && read == a_size)
                    return true;
                failed = true;
                return false;
            }

            HANDLE handle;
            std::uint64_t size = 0;
            // The file has these bytes but Windows did not give them: no answer about the save.
            mutable bool failed = false;
        };

        Checked CheckFile(const File& a_file)
        {
            const auto checked = a_file.size ? Check(a_file, a_file.size) : Checked{ State::kUnknown, {} };
            return a_file.failed ? Checked{ State::kUnknown, {} } : checked;
        }

        // The game's file class forgets a failed write at its next seek, and a save seeks several times. This one file gets a
        // copy of its function table for as long as the game writes it, with these two functions in front of the game's.
        namespace watch {
            constexpr std::size_t kDoWrite = 6, kSeek = 7;
            using DoWrite_t = std::size_t (*)(RE::BSFile*, const void*, std::size_t);
            using Seek_t = void (*)(RE::BSFile*, std::int64_t, std::uint32_t);
            // The type information in front of the 18 functions belongs to the table.
            std::array<std::uintptr_t, 1 + 18> table;
            const std::uintptr_t* stock;
            bool lost;

            bool Flush(RE::BSFile* a_file) { return Call<bool>(ids::FlushFile, a_file); }

            std::size_t DoWrite(RE::BSFile* a_file, const void* a_data, std::size_t a_size)
            {
                const auto written = reinterpret_cast<DoWrite_t>(stock[kDoWrite])(a_file, a_data, a_size);
                lost |= written != a_size;
                return written;
            }

            void Seek(RE::BSFile* a_file, std::int64_t a_offset, std::uint32_t a_from)
            {
                lost |= !Flush(a_file);
                reinterpret_cast<Seek_t>(stock[kSeek])(a_file, a_offset, a_from);
            }

            const std::uintptr_t*& TableOf(RE::BSFile* a_file) { return *reinterpret_cast<const std::uintptr_t**>(a_file); }

            void Start(RE::BSFile* a_file)
            {
                stock = TableOf(a_file);
                std::copy_n(stock - 1, table.size(), table.begin());
                table[1 + kDoWrite] = reinterpret_cast<std::uintptr_t>(&DoWrite);
                table[1 + kSeek] = reinterpret_cast<std::uintptr_t>(&Seek);
                lost = false;
                TableOf(a_file) = table.data() + 1;
            }

            // True when every byte of the save is on the disk, as far as Windows says.
            bool Finish(RE::BSFile* a_file)
            {
                TableOf(a_file) = stock;
                lost |= !a_file->good || !Flush(a_file);
                if (lost)
                    return false;
                // Without this the data may still be in Windows' memory while the older save is deleted.
                return ::FlushFileBuffers(a_file->systemFile.file) || !LostData(::GetLastError());
            }
        }

        struct Before {
            Before(RE::BGSSaveLoadManager* a_manager, const char* a_name) :
                name(a_name), path(FullPath(a_manager, a_name, false)), coSavePath(CoSavePath(path, name)),
                overwrites(!Absent(path)),
                hadCoSave(!Absent(coSavePath)),
                list(a_manager->saveGameList.begin(), a_manager->saveGameList.end()), count(a_manager->saveGameCount),
                number(a_manager->currentSaveGameNumber), recent(a_manager->mostRecentSaveGame ? a_manager->mostRecentSaveGame : ""),
                recentDevice(a_manager->mostRecentSaveGameDeviceID)
            {
                // Only a save under an old name replaces that save's co-save.
                if (!overwrites)
                    return;
                const File file{ coSavePath };
                coSave.resize(file.size);
                if (!file(0, coSave.data(), coSave.size()))
                    coSave.clear();
            }

            std::string name, path, coSavePath;
            bool overwrites, hadCoSave;
            std::vector<RE::BGSSaveLoadFileEntry*> list;
            std::uint32_t count, number;
            std::string recent;
            std::int32_t recentDevice;
            std::vector<char> coSave;
        };

        void RestoreCoSave(const Before& a_before)
        {
            if (a_before.coSave.empty()) {
                if (!a_before.hadCoSave)
                    ::DeleteFileA(a_before.coSavePath.c_str());
                return;
            }
            const auto file = ::CreateFileA(a_before.coSavePath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            DWORD written = 0;
            const bool whole = file != INVALID_HANDLE_VALUE &&
                               ::WriteFile(file, a_before.coSave.data(), static_cast<DWORD>(a_before.coSave.size()), &written, nullptr) && written == a_before.coSave.size();
            if (file != INVALID_HANDLE_VALUE)
                ::CloseHandle(file);
            if (!whole)
                spdlog::error("{}: the older co-save of '{}' could not be put back", kWriteFeature, a_before.name);
        }

        void Drop(RE::BGSSaveLoadManager* a_manager, void* a_file, const Before& a_before)
        {
            Call<void>(ids::CloseSaveFile, a_manager, a_file, false);
            ::DeleteFileA(FullPath(a_manager, a_before.name.c_str(), true).c_str());
            // The game's own delete is by the final name, which belongs to the older save when that one was to be replaced.
            if (a_before.overwrites)
                RestoreCoSave(a_before);
            else if (Absent(a_before.path))
                Call<void>(ids::DeleteSaveFile, a_manager, a_before.name.c_str(), std::int32_t{ -1 }, false);

            // The entry itself is not freed, as when the game takes one off the list.
            auto& list = a_manager->saveGameList;
            if (const auto added = OnlyNew(a_before.list, list)) {
                list.erase(list.begin() + static_cast<std::ptrdiff_t>(*added));
                a_manager->saveGameCount = a_before.count;
            }
            a_manager->currentSaveGameNumber = a_before.number;
            if (!a_before.recent.empty())
                Call<void>(ids::SetMostRecentSaveGame, a_manager, a_before.recent.c_str(), a_before.recentDevice);
            // The older save of this slot; the next good save of any kind would delete it.
            a_manager->savefileNameToDelete = "";
        }

        using SaveGameOnMemory_t = bool (*)(RE::BGSSaveLoadManager*, void*, std::int32_t, std::uint32_t, bool);

        bool SaveGameOnMemory(RE::BGSSaveLoadManager* a_manager, void* a_file, std::int32_t a_device, std::uint32_t a_stats, bool a_compress)
        {
            const auto original = reinterpret_cast<SaveGameOnMemory_t>(g_save[0]);
            static const REL::Relocation<std::uintptr_t> fileTable{ RE::VTABLE::BSFile[0] };
            auto* stream = a_file ? *reinterpret_cast<RE::BSFile**>(static_cast<std::byte*>(a_file) + ids::kSaveStream) : nullptr;
            // The game's own file object, opened to write. saveLoadFile is one the game keeps for other uses.
            if (!stream || a_file == a_manager->saveLoadFile || reinterpret_cast<std::uintptr_t>(watch::TableOf(stream)) != fileTable.address())
                return original(a_manager, a_file, a_device, a_stats, a_compress);

            const Before before{ a_manager, static_cast<const char*>(a_file) };
            watch::Start(stream);
            const bool saved = original(a_manager, a_file, a_device, a_stats, a_compress);
            bool written = watch::Finish(stream);
            if (!saved)
                return false;

            bool readBack = false, scriptsMissing = false;
            if (written) {
                const File file{ FullPath(a_manager, before.name.c_str(), true) };
                const auto checked = CheckFile(file);
                written = checked.state != State::kCutOff;
                readBack = checked.state == State::kWhole;
                scriptsMissing = checked.state == State::kWhole && ScriptsMissing(file, checked.places) && !file.failed;
            }
            if (written && !scriptsMissing) {
                spdlog::info("{}: '{}' {}", kWriteFeature, before.name, readBack ? "is whole" : "was written, but could not be read back");
                return true;
            }
            spdlog::error("{}: '{}' dropped, older saves stay: {}", kWriteFeature, before.name,
                scriptsMissing ? "the game's scripts did not stop for it, so it could never be loaded" : "it did not reach the disk whole");
            Drop(a_manager, a_file, before);
            using fusionframework::translations::Text;
            Tell(scriptsMissing ?
                     Text("The game could not save its scripts, so this save would not load. It was removed. Your older saves are still there. Load one of them if this happens again.") :
                     Text("The game could not write this save to the disk, so it was removed. Your older saves are still there. Check that the drive has free space, then save again."));
            return false;
        }

        bool CutOff(const char* a_name)
        {
            auto* manager = RE::BGSSaveLoadManager::GetSingleton();
            if (!manager || !a_name || !*a_name)
                return false;
            const File file{ FullPath(manager, a_name, false) };
            if (CheckFile(file).state != State::kCutOff)
                return false;
            spdlog::warn("{}: '{}' refused, the end of the file is missing ({} bytes left)", kLoadFeature, a_name, file.size);
            return true;
        }

        // Asked by Continue and by the list of saves; the game then says that the save is corrupt.
        bool IsCorrupt(RE::BGSSaveLoadFileEntry* a_entry)
        {
            if (reinterpret_cast<bool (*)(RE::BGSSaveLoadFileEntry*)>(g_load[0])(a_entry))
                return true;
            if (!CutOff(a_entry->fileName))
                return false;
            a_entry->corrupt = true;
            return true;
        }

        using DoLoadGame_t = bool (*)(RE::BGSSaveLoadManager*, const char*, std::int32_t, std::uint32_t, bool, bool);

        // Every other way to load: quickload, after death, the console. False is the game's own answer to an outdated save.
        bool DoLoadGame(RE::BGSSaveLoadManager* a_manager, const char* a_name, std::int32_t a_device, std::uint32_t a_stats, bool a_checkMods, bool a_force)
        {
            if (a_manager->saveLoadFile || !CutOff(a_name))
                return reinterpret_cast<DoLoadGame_t>(g_load[1])(a_manager, a_name, a_device, a_stats, a_checkMods, a_force);
            const auto* setting = RE::GameSettingCollection::GetSingleton()->GetSetting("sSaveGameCorruptMenuMessage");
            Tell(setting ? std::string{ setting->GetString() } : "The save game is corrupt and cannot be loaded.");
            return false;
        }
    }

    void InstallWriteCheck()
    {
        if (!VerifiedRuntime(kWriteFeature)) return;
        const auto entry = REL::Relocation<std::uintptr_t>{ ids::SaveGameOnMemory }.address();
        if (!VerifySite(kWriteFeature, entry, kSaveGameOnMemory)) return;
        if (Detour(kWriteFeature, std::array{ entry }, std::array{ reinterpret_cast<std::uintptr_t>(&SaveGameOnMemory) }, g_save))
            spdlog::info("{} installed", kWriteFeature);
    }

    void InstallLoadCheck()
    {
        if (!VerifiedRuntime(kLoadFeature)) return;
        const std::array entries{ REL::Relocation<std::uintptr_t>{ ids::IsCorrupt }.address(), REL::Relocation<std::uintptr_t>{ ids::DoLoadGame }.address() };
        if (!VerifySite(kLoadFeature, entries[0], kIsCorrupt) || !VerifySite(kLoadFeature, entries[1], kDoLoadGame)) return;
        if (Detour(kLoadFeature, entries, std::array{ reinterpret_cast<std::uintptr_t>(&IsCorrupt), reinterpret_cast<std::uintptr_t>(&DoLoadGame) }, g_load))
            spdlog::info("{} installed", kLoadFeature);
    }
}
