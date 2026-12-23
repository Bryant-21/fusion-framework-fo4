#include "fusionframework/Game.h"
#include "EnglishText.h"
#include "PatchRuntime.h"
#include "../GameIDs.h"
#include "EnglishTextRules.h"

namespace fusionfixes::englishtext
{
    namespace
    {
        using LoadChunkFn = void(RE::BSFixedStringCS*, RE::TESFile*);
        using GetTextFn = RE::BGSLocalizedStrings::ScrapStringBuffer*(
            const RE::BGSLocalizedStringDL*, RE::BGSLocalizedStrings::ScrapStringBuffer*, RE::TESFile*);

        LoadChunkFn* originalLoadChunk = nullptr;
        LoadChunkFn* originalLoadResponseChunk = nullptr;
        GetTextFn* originalGetText = nullptr;

        template <LoadChunkFn*& Original>
        void LoadChunk(RE::BSFixedStringCS* a_text, RE::TESFile* a_file)
        {
            Original(a_text, a_file);
            if (const auto utf8 = Windows1252ToUtf8(*a_text)) *a_text = *utf8;
        }

        RE::BGSLocalizedStrings::ScrapStringBuffer* GetText(
            const RE::BGSLocalizedStringDL* a_id, RE::BGSLocalizedStrings::ScrapStringBuffer* a_result, RE::TESFile* a_file)
        {
            auto* text = originalGetText(a_id, a_result, a_file);
            const auto utf8 = text->buffer.ptr ? Windows1252ToUtf8(text->GetString()) : std::nullopt;
            if (!utf8) return text;
            using AllocateFn = void(RE::MemoryManager::AutoScrapBuffer*, std::size_t, std::size_t);
            static REL::Relocation<AllocateFn*> allocate{ RE::ID::MemoryManager::AutoScrapBuffer::ctor2 };
            RE::MemoryManager::AutoScrapBuffer larger;
            allocate(&larger, utf8->size() + 1, 8);
            std::memcpy(larger.ptr, utf8->c_str(), utf8->size() + 1);
            std::swap(text->buffer.ptr, larger.ptr);
            text->offset = 0;
            return text;
        }
    }

    void Install()
    {
        if (!VerifiedRuntime("english text")) return;
        using namespace fusionframework::ids::EnglishText;
        const std::array hooks{
            fusionframework::hooks::Hook{ LocalizedStringLoadChunk, reinterpret_cast<void*>(&LoadChunk<originalLoadChunk>), reinterpret_cast<void**>(&originalLoadChunk) },
            fusionframework::hooks::Hook{ LocalizedStringILLoadChunk, reinterpret_cast<void*>(&LoadChunk<originalLoadResponseChunk>), reinterpret_cast<void**>(&originalLoadResponseChunk) },
            fusionframework::hooks::Hook{ RE::ID::BGSLocalizedStringDL::GetText, reinterpret_cast<void*>(&GetText), reinterpret_cast<void**>(&originalGetText) },
        };
        if (fusionframework::hooks::Install(hooks, "english text")) spdlog::info("english text: Windows-1252 text is converted to UTF-8");
    }
}
