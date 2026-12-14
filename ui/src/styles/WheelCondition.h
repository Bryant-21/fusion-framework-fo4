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

    inline float Threshold(const Slot& slot) {
        float t = 0;
        if (const auto* scope = MeterScope::current)
            for (std::size_t i = 0; i < scope->model.slots.size(); ++i)
                if (&slot == &scope->model.slots[i]) { t = scope->thresholds[i]; break; }
        return t;
    }

    inline void Meter(ImDrawList* dl, ImVec2 a, ImVec2 b, const Slot& slot, ImU32 ink, ImU32 dim) {
        styles::ConditionFill(dl, a, b, slot.condition, Threshold(slot), ink, dim);
    }
}
