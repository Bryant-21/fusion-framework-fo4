#pragma once

#include <utility>

namespace fusionfixes::streaming {
struct ShapeBatch {
    void* task;
    void* first{};
    void* partner{};
    bool processing{};
    bool nested{};
    bool submitted{};

    template <class Process>
    void Visit(void* owner, void* shape, Process&& process)
    {
        if (processing || owner != task || !shape) return process(owner, shape);
        if (!first) {
            first = shape;
            return;
        }
        processing = true;
        auto* lead = std::exchange(first, nullptr);
        if (lead != shape) partner = shape;
        process(task, lead);
        // Duplicates and shapes that never needed a buffer wait stay in native order.
        if (lead == shape || partner) {
            partner = nullptr;
            process(task, shape);
        }
        processing = false;
    }

    template <class Process>
    bool WhilePending(Process&& process)
    {
        if (!partner) return false;
        // Keep both native clones on the stack until their own waits have completed.
        nested = true;
        submitted = false;
        process(task, std::exchange(partner, nullptr));
        nested = false;
        return submitted;
    }

    template <class Process>
    void Finish(Process&& process)
    {
        if (first) process(task, std::exchange(first, nullptr));
    }
};
}
