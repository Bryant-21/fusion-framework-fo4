#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace fusionfixes::freezereporter {
    // A game function that waits for a lock with the lock's address in RDI: the owner's thread id at +0, the count at +4.
    struct LockFunction {
        std::uintptr_t start = 0;
        const char* name = "";
    };

    struct AddressId {
        std::uint64_t id = 0;
        std::uint64_t offset = 0;
    };

    struct Frozen {
        std::uint32_t mainThread = 0;
        const char* about = "";  // the first lines of the report
        std::span<const LockFunction> locks;
        std::uintptr_t game = 0;  // the module that `ids` describe
        std::span<const AddressId> ids;
    };

    // The memory a report needs is taken here, while the game still runs.
    class Reporter {
    public:
        Reporter();
        ~Reporter();

        bool Write(const wchar_t* a_file, const Frozen& a_frozen);

    private:
        struct Memory;
        std::unique_ptr<Memory> memory_;
    };
}
