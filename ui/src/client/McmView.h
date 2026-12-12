#pragma once
#include "client/ChordEditor.h"
#include "core/Mcm.h"
#include <array>
#include <functional>

namespace fusionui::mcm {
    class View {
    public:
        using Submit = std::function<void(std::size_t, const Json&)>;
        static bool Navigation(const Menu& menu, std::size_t& page);
        void Draw(const Menu& menu, std::size_t page, const Submit& submit, const keys::Editing* editing = nullptr);
    private:
        keys::ChordEditor chords_;
        std::map<int, std::array<char, 4096>> buffers_;
        std::map<int, Json> edits_;
        std::string page_;
    };
}
