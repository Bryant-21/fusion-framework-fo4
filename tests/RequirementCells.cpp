#include "fusionui/screens/RequirementCells.h"

#include <cassert>
#include <cmath>

using namespace fusionui::requirements;

int main() {
    std::array<Cell, 2> result;
    assert(!Decode("damage.ballistic", result));
    std::string data(prefix);
    assert(!Decode(data, result));
    assert(!Append(data, "", false, {}));
    assert(!Append(data, std::string(maxLength + 1, 'x'), false, {}));
    const Run invalid[]{{63, 1, 2, 255}};
    assert(!Append(data, "5", false, invalid));
    assert(data == prefix);

    const Run glyph[]{{0, 0, 64, 255}, {63, 63, 1, 128}};
    assert(Append(data, "45", true, glyph));
    const auto boundary = data.size();
    assert(Decode(data, result) == 1);
    assert(result[0].unmet && result[0].text == "45");
    assert(result[0].runs.size() == 2 && result[0].runs[1].alpha == 128);
    assert(Append(data, "力量 7", false, {}));
    assert(Decode(data, result) == 2);
    assert(!result[1].unmet && result[1].text == "力量 7" && result[1].runs.empty());
    for (std::size_t n = 0; n < data.size(); ++n)
        if (n != boundary) assert(!Decode(std::string_view(data).substr(0, n), result));
    auto broken = data;
    broken[prefix.size() + 4] = 2;
    assert(!Decode(broken, result));
    broken = data;
    broken[boundary - 2] = 2;
    assert(!Decode(broken, result));

    for (float width : {40.0F, 300.0F}) {
        unsigned labels = 0, icons = 0;
        float edge = width;
        auto measure = [](std::string_view s) { return float(s.size()) * 7; };
        auto label = [&](float x, float size, std::string_view s, bool unmet) {
            assert(x <= edge && size > 0 && size <= 14);
            assert(unmet == (labels == 1));
            edge = x - measure(s) * size / 14;
            ++labels;
        };
        auto icon = [&](float x, float size, const auto& runs, bool unmet) {
            assert(x - size / 2 >= -0.001F && x + size / 2 <= edge);
            assert(runs.size() == 2 && unmet);
            ++icons;
        };
        assert(!Draw(data, width, width, 14, measure, label, icon));
        assert(!Draw(broken, 0, width, 14, measure, label, icon));
        assert(Draw(data, 0, width, 14, measure, label, icon));
        assert(labels == 2 && icons == 1);
    }
    assert(Append(data, "3", false, {}));
    assert(!Decode(data, result));
}
