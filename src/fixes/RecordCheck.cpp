#include "fusionframework/Game.h"

#include "RecordCheck.h"
#include "RecordCheckRules.h"

#include <chrono>
#include <string>

namespace fusionfixes::recordcheck {
    namespace {
        using Property = RE::BGSMod::Property::Mod;
        using Type = RE::BGSMod::Property::TYPE;

        struct Totals {
            std::size_t records = 0;
            std::size_t problems = 0;
        };

        std::string Describe(const RE::TESForm& a_form)
        {
            // The last plugin that changed the record is the one the game read.
            const auto* file = a_form.GetFile();
            return std::format("{} {:08X} \"{}\" of {}", a_form.GetFormTypeString(), a_form.GetFormID(), RE::TESFullName::GetFullName(a_form),
                file ? file->GetFilename() : "no plugin");
        }

        template <class Form, class Check>
        void ForEach(Totals& a_totals, Check a_check)
        {
            for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<Form>()) {
                // Until a record is linked its pointers still hold record numbers.
                if (!form || !form->IsInitialized())
                    continue;
                ++a_totals.records;
                a_check(*form);
            }
        }

        void CheckAttachPoints(const RE::TESForm& a_form, RE::BGSAttachParentArray& a_points, Totals& a_totals)
        {
            if (!a_points.array)
                return;
            static_assert(sizeof(*a_points.array) == sizeof(std::uint16_t));
            const auto left = KeepKnown({ &a_points.array->keywordIndex, a_points.size });
            if (left == a_points.size)
                return;
            spdlog::warn("record check: {} names {} attach point(s) that do not exist; removed", Describe(a_form), a_points.size - left);
            a_points.size = left;
            ++a_totals.problems;
        }

        void CheckProperties(const RE::BGSMod::Attachment::Mod& a_mod, Totals& a_totals)
        {
            constexpr auto kProperties = static_cast<std::uint8_t>(RE::BGSMod::Property::BLOCKIDS::kPMOD);
            for (auto& property : a_mod.GetBuffer<Property>(kProperties)) {
                const auto expected = RecordKind(static_cast<std::uint8_t>(a_mod.targetFormType.underlying()), property.target);
                if (!expected || !property.data.form)
                    continue;
                if (property.type != Type::kForm) {
                    auto* form = property.type == Type::kPair ? RE::TESForm::GetFormByID(property.data.fv.formID) : nullptr;
                    const bool fits = form && Fits(expected, static_cast<std::uint8_t>(form->GetFormType()));
                    spdlog::warn("record check: {}: the value of property {} is not stored as a record; {}", Describe(a_mod),
                        std::uint32_t{ property.target }, fits ? "now " + Describe(*form) : "now empty");
                    property.data.form = fits ? form : nullptr;
                    property.type = Type::kForm;
                    ++a_totals.problems;
                } else if (expected == kLeveledItem && !Fits(expected, static_cast<std::uint8_t>(property.data.form->GetFormType()))) {
                    spdlog::warn("record check: {}: the ammo list for NPCs is {}, not a leveled list; now empty", Describe(a_mod),
                        Describe(*property.data.form));
                    property.data.form = nullptr;
                    ++a_totals.problems;
                }
            }
        }
    }

    void Run(bool a_attachPoints, bool a_properties)
    {
        if (!RE::TESDataHandler::GetSingleton())
            return;
        const auto start = std::chrono::steady_clock::now();
        Totals totals;
        const auto points = [&](auto& a_form) { CheckAttachPoints(a_form, a_form.attachParents, totals); };
        if (a_attachPoints) {
            ForEach<RE::TESObjectWEAP>(totals, points);
            ForEach<RE::TESObjectARMO>(totals, points);
            ForEach<RE::TESFurniture>(totals, points);
            ForEach<RE::TESNPC>(totals, points);
            ForEach<RE::TESRace>(totals, points);
        }
        ForEach<RE::BGSMod::Attachment::Mod>(totals, [&](auto& a_mod) {
            if (a_attachPoints) points(a_mod);
            if (a_properties) CheckProperties(a_mod, totals);
        });
        spdlog::info("record check: {} records, {} repaired, {:.1f} ms", totals.records, totals.problems,
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    }
}
