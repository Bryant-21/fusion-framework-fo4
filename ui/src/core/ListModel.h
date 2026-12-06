#pragma once

namespace fusionui::core {
    class ListModel {
    public:
        // An empty list selects -1.
        void SetCount(int count);
        void SetVisibleRows(int rows);
        void Select(int index);
        void Move(int delta, bool wrap);
        void Page(int direction);

        [[nodiscard]] int Count() const { return count_; }
        [[nodiscard]] int Selected() const { return selected_; }
        [[nodiscard]] int First() const { return first_; }
        [[nodiscard]] int VisibleRows() const { return visible_; }
        [[nodiscard]] int Last() const;  // last visible index, exclusive

    private:
        void Follow();

        int count_{0};
        int visible_{1};
        int selected_{-1};
        int first_{0};
    };
}
