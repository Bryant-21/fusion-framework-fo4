#pragma once

#include <cstddef>
#include <utility>
#include <vector>

namespace fusionfixes::visibilitychanges
{
    // Work that must not start again inside itself. A change that arrives while it runs waits until it is done.
    template <class Change>
    class OneAtATime
    {
    public:
        // True when the change was put aside, for the Run that is under way on this thread.
        bool Wait(Change a_change)
        {
            if (!_busy)
                return false;
            _waiting.push_back(std::move(a_change));
            return true;
        }

        template <class Work, class Apply>
        void Run(Work a_work, Apply a_apply)
        {
            _busy = true;
            a_work();
            // Applying one can bring more.
            for (std::size_t i = 0; i < _waiting.size(); ++i) {
                const auto change = std::move(_waiting[i]);
                a_apply(change);
            }
            _waiting.clear();
            _busy = false;
        }

    private:
        bool _busy = false;
        std::vector<Change> _waiting;
    };
}
