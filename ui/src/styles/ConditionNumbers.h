#pragma once
#include <atomic>
#include <cmath>
#include <string>
#include <string_view>

namespace fusionui::styles {
    enum class ConditionNumbers { Off, Left, Center, Right };
    inline std::atomic<ConditionNumbers> conditionNumbers{ConditionNumbers::Off};

    inline void SetConditionNumbers(bool enabled, const char* alignment) {
        const std::string_view key = alignment ? alignment : "";
        conditionNumbers = !enabled ? ConditionNumbers::Off : key == "left" ? ConditionNumbers::Left :
                           key == "right" ? ConditionNumbers::Right : ConditionNumbers::Center;
    }

    inline std::string ConditionPercent(float value) {
        return std::to_string(std::lround(value * 100.0F)) + "%";
    }

    inline float ConditionTextX(ConditionNumbers mode, float x, float width, float textWidth, float inset) {
        if (mode == ConditionNumbers::Left) return x + inset;
        if (mode == ConditionNumbers::Right) return x + width - inset - textWidth;
        return x + (width - textWidth) * 0.5F;
    }
}
