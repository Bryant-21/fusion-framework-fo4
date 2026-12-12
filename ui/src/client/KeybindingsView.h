#pragma once
#include "client/ChordEditor.h"
#include "fusionui/Common.h"
#include <array>
#include <imgui.h>

namespace fusionui::keys {
    class View {
    public:
        void Navigation();
        bool Draw(const Editing& editing);
    private:
        bool coverage_{}, gamepad_{}, conflictsOnly_{}, showMap_{};
        std::string context_, source_;
        int selectedKey_ = -1;
        std::array<char, 128> search_{};
        std::vector<Collision> levels_;
        bool diagramClicked_{};
        ChordEditor chords_;
        void Map(const Snapshot& snapshot, const std::vector<std::size_t>& visible);
        void Key(const Snapshot& snapshot, const std::vector<std::size_t>& visible, int code, float x, float y, float width, float height);
        void Coverage(const Snapshot& snapshot);
        void Controller(const Snapshot& snapshot, const std::vector<std::size_t>& visible, float width, float height);
        void Mouse(const Snapshot& snapshot, const std::vector<std::size_t>& visible, ImVec2 origin, float scale);
        void DiagramButton(const Snapshot& snapshot, const std::vector<std::size_t>& visible, int code,
            const std::vector<ImVec2>& shape, const char* label, std::uint32_t pad = common::kNoPad);
    };
}
