#pragma once
#include "styles/ConditionFill.h"
#include "fusionui/screens/WheelCondition.h"

namespace fusionui::screens::wheel {
    struct MeterScope {
        static inline thread_local const MeterScope* current{};
        const Model& model;
        const Thresholds& thresholds;
        const MeterScope* previous = current;
        MeterScope(const Model& m, const Thresholds& t) : model(m), thresholds(t) { current = this; }
        ~MeterScope() { current = previous; }
    };

    struct ExtraHints {
        static inline thread_local std::span<const fo4::Hint> current{};
        std::span<const fo4::Hint> previous = current;
        explicit ExtraHints(std::span<const fo4::Hint> hints) { current = hints; }
        ~ExtraHints() { current = previous; }
    };

    struct LowerScope {
        static inline thread_local const LowerMeters* current{};
        const LowerMeters* previous = current;
        explicit LowerScope(const LowerMeters& meters) { current = &meters; }
        ~LowerScope() { current = previous; }
    };

    // The pair's second bar for the model's `slot`, or null.
    inline const LowerMeter* LowerOf(const Model& model, const Slot& slot) {
        if (const auto* meters = LowerScope::current)
            for (std::size_t i = 0; i < model.slots.size(); ++i)
                if (&slot == &model.slots[i]) return (*meters)[i].condition >= 0 ? &(*meters)[i] : nullptr;
        return nullptr;
    }

    inline float Threshold(const Slot& slot) {
        float t = 0;
        if (const auto* scope = MeterScope::current)
            for (std::size_t i = 0; i < scope->model.slots.size(); ++i)
                if (&slot == &scope->model.slots[i]) { t = scope->thresholds[i]; break; }
        return t;
    }
}
