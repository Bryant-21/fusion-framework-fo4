#include "FreezeReport.h"

#include "FreezeReporterRules.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <wct.h>
#include <winternl.h>

#include <algorithm>
#include <array>
#include <format>
#include <string_view>

// A frozen thread may hold the heap's or the loader's lock for good, so nothing here allocates or asks the loader for a
// name, and while a thread is suspended there are only system calls that take no lock in the process.
namespace fusionfixes::freezereporter {
    namespace {
        using NextThread = NTSTATUS(NTAPI*)(HANDLE, HANDLE, ACCESS_MASK, ULONG, ULONG, PHANDLE);
        using QueryMemory = NTSTATUS(NTAPI*)(HANDLE, PVOID, int, PVOID, SIZE_T, PSIZE_T);
        using QueryThread = NTSTATUS(NTAPI*)(HANDLE, int, PVOID, ULONG, PULONG);
        constexpr int kMappedFileName = 2;
        constexpr int kThreadName = 38;

        constexpr std::size_t kThreads = 256;
        constexpr std::size_t kFrames = 64;
        constexpr std::size_t kStackBytes = 256 * 1024;

        struct Frame {
            std::uintptr_t address = 0;
            std::uintptr_t function = 0;
            std::uintptr_t rdi = 0;
            std::uint64_t id = 0;
        };

        struct Stack {
            std::uint32_t thread = 0;
            std::uint32_t count = 0;
            bool complete = false;
            std::array<Frame, kFrames> frames{};
            std::array<char, 64> name{};
        };

        struct Lock {
            std::uint32_t owner = 0;
            std::uint32_t count = 0;
        };

        struct FunctionId {
            std::uint64_t offset = 0;
            std::uint64_t id = 0;
        };

        bool Read(std::uintptr_t a_from, void* a_to, std::size_t a_size)
        {
            SIZE_T read = 0;
            return ::ReadProcessMemory(::GetCurrentProcess(), reinterpret_cast<const void*>(a_from), a_to, a_size, &read) && read == a_size;
        }

        struct Narrow {
            std::array<char, 128> text{};

            // The part after the last backslash.
            explicit Narrow(const UNICODE_STRING& a_name)
            {
                const std::wstring_view all{ a_name.Buffer, a_name.Length / sizeof(wchar_t) };
                const auto name = all.substr(all.find_last_of(L'\\') + 1);
                if (!name.empty())
                    ::WideCharToMultiByte(CP_UTF8, 0, name.data(), static_cast<int>(name.size()), text.data(), static_cast<int>(text.size() - 1), nullptr, nullptr);
            }
        };

        class File {
        public:
            explicit File(const wchar_t* a_path) :
                handle_(::CreateFileW(a_path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr))
            {}
            ~File()
            {
                if (*this)
                    ::CloseHandle(handle_);
            }
            File(const File&) = delete;
            File& operator=(const File&) = delete;
            explicit operator bool() const { return handle_ != INVALID_HANDLE_VALUE; }

            void Text(std::string_view a_text)
            {
                DWORD written = 0;
                ::WriteFile(handle_, a_text.data(), static_cast<DWORD>(a_text.size()), &written, nullptr);
            }

            template <class... Args>
            void Line(std::format_string<Args...> a_format, Args&&... a_args)
            {
                std::array<char, 1024> line;
                const auto end = std::format_to_n(line.data(), line.size() - 2, a_format, std::forward<Args>(a_args)...).out;
                end[0] = '\r';
                end[1] = '\n';
                Text({ line.data(), end + 2 });
            }

        private:
            HANDLE handle_;
        };

        // Large functions have several entries; the chain ends at the one with the function's own start.
        DWORD FunctionStart(DWORD64 a_image, const RUNTIME_FUNCTION* a_function)
        {
            for (int i = 0; i < 32; ++i) {
                const auto* info = reinterpret_cast<const std::uint8_t*>(a_image + a_function->UnwindData);
                if (!(info[0] >> 3 & UNW_FLAG_CHAININFO))
                    break;
                a_function = reinterpret_cast<const RUNTIME_FUNCTION*>(info + 4 + 2 * ((info[2] + 1) & ~1));
            }
            return a_function->BeginAddress;
        }
    }

    struct Reporter::Memory {
        alignas(16) std::array<std::byte, kStackBytes> copy;
        CONTEXT context;
        std::uintptr_t copiedFrom = 0;
        std::size_t copied = 0;
        std::array<Stack, kThreads + 1> stacks;  // the last one: the main thread a second time
        std::array<FunctionId, (kThreads + 1) * kFrames> functions;
        std::array<Wait, kThreads> waits;
        std::array<WAITCHAIN_NODE_INFO, WCT_MAX_NODE_COUNT> chain;
        alignas(UNICODE_STRING) std::array<std::byte, 2048> name;

        NextThread nextThread = nullptr;
        QueryMemory queryMemory = nullptr;
        QueryThread queryThread = nullptr;

        bool CopyStack(HANDLE a_thread)
        {
            copied = 0;
            context.ContextFlags = CONTEXT_FULL;
            if (::SuspendThread(a_thread) == static_cast<DWORD>(-1))
                return false;
            MEMORY_BASIC_INFORMATION region{};
            // GetThreadContext also waits until the thread has really stopped.
            if (::GetThreadContext(a_thread, &context) && ::VirtualQuery(reinterpret_cast<const void*>(context.Rsp), &region, sizeof(region))) {
                copiedFrom = context.Rsp & ~std::uintptr_t{ 15 };
                const auto end = reinterpret_cast<std::uintptr_t>(region.BaseAddress) + region.RegionSize;
                const auto size = std::min<std::size_t>(end - copiedFrom, copy.size());
                if (Read(copiedFrom, copy.data(), size))
                    copied = size;
            }
            ::ResumeThread(a_thread);
            return copied != 0;
        }

        // The thread runs again and may change its stack, so the copy is walked. Its pointers into the stack point into the copy.
        void Walk(Stack& a_stack)
        {
            const auto base = reinterpret_cast<std::uintptr_t>(copy.data());
            const auto move = [&](DWORD64& a_value) {
                if (a_value - copiedFrom < copied)
                    a_value += base - copiedFrom;
            };
            for (std::size_t i = 0; i + sizeof(DWORD64) <= copied; i += sizeof(DWORD64))
                move(*reinterpret_cast<DWORD64*>(copy.data() + i));
            for (auto* value = &context.Rax; value <= &context.R15; ++value)
                move(*value);

            a_stack.count = 0;
            a_stack.complete = false;
            __try {
                while (a_stack.count < kFrames) {
                    if (!context.Rip) {
                        a_stack.complete = true;
                        return;
                    }
                    DWORD64 image = 0;
                    auto* function = ::RtlLookupFunctionEntry(context.Rip, &image, nullptr);
                    auto& frame = a_stack.frames[a_stack.count];
                    frame = { context.Rip, function ? image + FunctionStart(image, function) : 0,
                        context.Rdi - base < copied ? context.Rdi - base + copiedFrom : context.Rdi, 0 };
                    if (context.Rsp - base >= copied - sizeof(DWORD64))
                        return;
                    if (function) {
                        void* handler = nullptr;
                        DWORD64 establisher = 0;
                        ::RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, context.Rip, function, &context, &handler, &establisher, nullptr);
                    } else if (!a_stack.count) {
                        context.Rip = *reinterpret_cast<const DWORD64*>(context.Rsp);
                        context.Rsp += sizeof(DWORD64);
                    } else {
                        ++a_stack.count;
                        return;
                    }
                    ++a_stack.count;
                }
            } __except (EXCEPTION_EXECUTE_HANDLER) {
            }
        }

        void Capture(HANDLE a_thread, std::uint32_t a_id, Stack& a_stack)
        {
            a_stack.thread = a_id;
            a_stack.count = 0;
            if (CopyStack(a_thread))
                Walk(a_stack);
            a_stack.name = {};
            if (queryThread && queryThread(a_thread, kThreadName, name.data(), static_cast<ULONG>(name.size()), nullptr) >= 0) {
                const Narrow narrow{ *reinterpret_cast<const UNICODE_STRING*>(name.data()) };
                std::copy_n(narrow.text.data(), a_stack.name.size() - 1, a_stack.name.data());
            }
        }

        std::size_t CaptureAll(std::uint32_t a_mainThread)
        {
            constexpr ACCESS_MASK access = THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION;
            std::size_t count = 0;
            if (const HANDLE main = ::OpenThread(access, FALSE, a_mainThread)) {
                Capture(main, a_mainThread, stacks[count++]);
                ::CloseHandle(main);
            }
            HANDLE thread = nullptr;
            while (nextThread && count < kThreads) {
                HANDLE next = nullptr;
                const bool found = nextThread(::GetCurrentProcess(), thread, access, 0, 0, &next) >= 0;
                if (thread)
                    ::CloseHandle(thread);
                thread = found ? next : nullptr;
                if (!found)
                    break;
                const auto id = ::GetThreadId(thread);
                if (id && id != a_mainThread && id != ::GetCurrentThreadId())
                    Capture(thread, id, stacks[count++]);
            }
            if (thread)
                ::CloseHandle(thread);
            return count;
        }

        // One pass over the address library, which is sorted by id and has over a million rows.
        void FindIds(std::span<Stack> a_stacks, const Frozen& a_frozen)
        {
            std::size_t count = 0;
            const auto ofGame = [&](const Frame& a_frame) { return a_frame.function && Module(a_frame.address) == a_frozen.game; };
            for (const auto& stack : a_stacks)
                for (const auto& frame : std::span{ stack.frames }.first(stack.count))
                    if (ofGame(frame))
                        functions[count++] = { frame.function - a_frozen.game, 0 };
            const auto wanted = std::span{ functions }.first(count);
            std::ranges::sort(wanted, {}, &FunctionId::offset);
            for (const auto& entry : a_frozen.ids)
                for (auto it = std::ranges::lower_bound(wanted, entry.offset, {}, &FunctionId::offset); it != wanted.end() && it->offset == entry.offset; ++it)
                    it->id = entry.id;
            for (auto& stack : a_stacks)
                for (auto& frame : std::span{ stack.frames }.first(stack.count))
                    if (ofGame(frame))
                        frame.id = std::ranges::lower_bound(wanted, frame.function - a_frozen.game, {}, &FunctionId::offset)->id;
        }

        static std::uintptr_t Module(std::uintptr_t a_address)
        {
            MEMORY_BASIC_INFORMATION region{};
            return ::VirtualQuery(reinterpret_cast<const void*>(a_address), &region, sizeof(region)) && region.Type == MEM_IMAGE ?
                       reinterpret_cast<std::uintptr_t>(region.AllocationBase) :
                       0;
        }

        void WriteAddress(File& a_file, std::string_view a_before, std::uintptr_t a_address, std::string_view a_after)
        {
            const auto module = Module(a_address);
            if (module && queryMemory && queryMemory(::GetCurrentProcess(), reinterpret_cast<void*>(module), kMappedFileName, name.data(), name.size(), nullptr) >= 0) {
                const Narrow file{ *reinterpret_cast<const UNICODE_STRING*>(name.data()) };
                a_file.Line("{}{}+{:X}{}", a_before, file.text.data(), a_address - module, a_after);
            } else {
                a_file.Line("{}{:X}{}", a_before, a_address, a_after);
            }
        }

        void WriteStack(File& a_file, const Stack& a_stack)
        {
            for (const auto& frame : std::span{ a_stack.frames }.first(a_stack.count)) {
                std::array<char, 64> id{};
                if (frame.id)
                    std::format_to_n(id.data(), id.size() - 1, "  (id {}+{:X})", frame.id, frame.address - frame.function);
                WriteAddress(a_file, "    ", frame.address, id.data());
            }
            if (!a_stack.complete)
                a_file.Line("    (the rest could not be read)");
        }

        // The owner, if one is known.
        std::uint32_t WriteLock(File& a_file, const Stack& a_stack, std::span<const LockFunction> a_locks)
        {
            for (const auto& frame : std::span{ a_stack.frames }.first(a_stack.count)) {
                const auto function = std::ranges::find(a_locks, frame.function, &LockFunction::start);
                Lock lock;
                if (!frame.function || function == a_locks.end() || !Read(frame.rdi, &lock, sizeof(lock)) || !lock.count || lock.owner == a_stack.thread)
                    continue;
                std::array<char, 160> after{};
                if (lock.owner)
                    std::format_to_n(after.data(), after.size() - 1, ", owned by thread {} (count {:X})", lock.owner, lock.count);
                else
                    std::format_to_n(after.data(), after.size() - 1, ", held by {} readers, which the lock does not name", lock.count & 0x0FFFFFFF);
                std::array<char, 96> before{};
                std::format_to_n(before.data(), before.size() - 1, "  Waits in {} for the lock at ", function->name);
                WriteAddress(a_file, before.data(), frame.rdi, after.data());
                return lock.owner;
            }
            return 0;
        }

        // Critical sections, mutexes and threads that wait for a thread: Windows knows their owners.
        std::uint32_t WindowsWait(HWCT a_session, std::uint32_t a_thread, const char*& a_what)
        {
            auto count = static_cast<DWORD>(chain.size());
            BOOL cycle = FALSE;
            if (!::GetThreadWaitChain(a_session, 0, 0, a_thread, &count, chain.data(), &cycle) || count < 3 || chain[2].ObjectType != WctThreadType)
                return 0;
            switch (chain[1].ObjectType) {
            case WctCriticalSectionType: a_what = "a critical section owned by"; break;
            case WctMutexType: a_what = "a mutex owned by"; break;
            case WctSendMessageType: a_what = "an answer to a window message from"; break;
            case WctThreadWaitType: a_what = "the end of"; break;
            default: a_what = "something held by"; break;
            }
            return chain[2].ThreadObject.ThreadId;
        }
    };

    Reporter::Reporter() : memory_(std::make_unique<Memory>())
    {
        if (const auto ntdll = ::GetModuleHandleW(L"ntdll.dll")) {
            memory_->nextThread = reinterpret_cast<NextThread>(::GetProcAddress(ntdll, "NtGetNextThread"));
            memory_->queryMemory = reinterpret_cast<QueryMemory>(::GetProcAddress(ntdll, "NtQueryVirtualMemory"));
            memory_->queryThread = reinterpret_cast<QueryThread>(::GetProcAddress(ntdll, "NtQueryInformationThread"));
        }
    }

    Reporter::~Reporter() = default;

    bool Reporter::Write(const wchar_t* a_file, const Frozen& a_frozen)
    {
        auto& memory = *memory_;
        File file{ a_file };
        if (!file)
            return false;
        file.Text(a_frozen.about);
        file.Line("");

        const auto stacks = std::span{ memory.stacks }.first(memory.CaptureAll(a_frozen.mainThread));
        if (stacks.empty())
            return false;
        // Whether the main thread waits or runs in circles shows only in a second look.
        auto& again = memory.stacks.back();
        ::Sleep(1000);
        again.count = 0;
        if (const HANDLE main = ::OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, a_frozen.mainThread)) {
            memory.Capture(main, a_frozen.mainThread, again);
            ::CloseHandle(main);
        }
        memory.FindIds(memory.stacks, a_frozen);

        std::size_t waits = 0;
        for (const auto& stack : stacks) {
            file.Line("Thread {} {}{}", stack.thread, stack.name.data(), stack.thread == a_frozen.mainThread ? " (the game's main thread)" : "");
            if (const auto owner = memory.WriteLock(file, stack, a_frozen.locks))
                memory.waits[waits++] = { stack.thread, owner };
            memory.WriteStack(file, stack);
            if (stack.thread == a_frozen.mainThread) {
                file.Line("  One second later:");
                memory.WriteStack(file, again);
            }
            file.Line("");
        }

        // Last, because Windows allocates memory for these answers.
        file.Line("Who waits for whom");
        if (const auto session = ::OpenThreadWaitChainSession(0, nullptr)) {
            for (const auto& stack : stacks) {
                const char* what = "";
                const auto known = std::ranges::contains(std::span{ memory.waits }.first(waits), stack.thread, &Wait::thread);
                const auto owner = known ? 0 : memory.WindowsWait(session, stack.thread, what);
                if (!owner)
                    continue;
                file.Line("  Thread {} waits for {} thread {}", stack.thread, what, owner);
                memory.waits[waits++] = { stack.thread, owner };
            }
            ::CloseThreadWaitChainSession(session);
        }
        const auto all = std::span{ memory.waits }.first(waits);
        for (const auto& wait : all) {
            const auto ring = RingFrom(all, wait.thread);
            if (!ring)
                continue;
            file.Line("  DEADLOCK, {} threads wait for each other:", ring);
            auto thread = wait.thread;
            for (std::size_t i = 0; i < ring; ++i) {
                const auto owner = std::ranges::find(all, thread, &Wait::thread)->owner;
                file.Line("    thread {} waits for thread {}", thread, owner);
                thread = owner;
            }
        }
        file.Line("End of report");
        return true;
    }
}
