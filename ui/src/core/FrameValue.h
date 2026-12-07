#pragma once
#include <optional>

namespace fusionui::core {
    // A value read at most once between Begin and End, and on every call outside them. One thread.
    template <class T>
    class FrameValue {
    public:
        void Begin() { inside_ = true; value_.reset(); }
        void End() { inside_ = false; }
        template <class Read>
        T Get(Read read) {
            if (!inside_) return read();
            if (!value_) value_ = read();
            return *value_;
        }

    private:
        bool inside_{};
        std::optional<T> value_;
    };
}
