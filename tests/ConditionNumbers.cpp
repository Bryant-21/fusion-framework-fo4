#include "styles/ConditionNumbers.h"

#include <cassert>

using namespace fusionui::styles;

int main() {
    SetConditionNumbers(false, "left");
    assert(conditionNumbers.load() == ConditionNumbers::Off);
    SetConditionNumbers(true, nullptr);
    assert(conditionNumbers.load() == ConditionNumbers::Center);
    SetConditionNumbers(true, "unknown");
    assert(conditionNumbers.load() == ConditionNumbers::Center);
    for (float width : {44.F, 86.F, 136.F, 160.F}) {
        const float size = 28;
        SetConditionNumbers(true, "left");
        assert(ConditionTextX(conditionNumbers.load(), 10, width, size, 3) == 13);
        SetConditionNumbers(true, "center");
        assert(ConditionTextX(conditionNumbers.load(), 10, width, size, 3) == 10 + (width - size) / 2);
        SetConditionNumbers(true, "right");
        assert(ConditionTextX(conditionNumbers.load(), 10, width, size, 3) == 10 + width - size - 3);
    }
    assert(ConditionPercent(0) == "0%");
    assert(ConditionPercent(.28F) == "28%");
    assert(ConditionPercent(.839F) == "84%");
    assert(ConditionPercent(1) == "100%");
    assert(ConditionPercent(1.75F) == "175%");
    assert(ConditionPercent(2) == "200%");
}
