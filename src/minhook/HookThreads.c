// MinHook's hook.c, unchanged, with other thread listing calls. A Toolhelp snapshot always holds every thread of the PC, and
// MinHook takes one each time it switches a hook on: about 70 ms with 11,000 threads. NtGetNextThread walks one process.
#include <windows.h>
#include <tlhelp32.h>

#include "HookThreads.h"

typedef LONG(NTAPI* NtGetNextThreadFn)(HANDLE, HANDLE, ACCESS_MASK, ULONG, ULONG, PHANDLE);

// MinHook's own lock guards these: it lists threads only while it holds it.
static NtGetNextThreadFn nextThread;
static BOOL ownThreads;
static LARGE_INTEGER started;
static FusionHookThreadLists stats;

FusionHookThreadLists FusionHookThreadStats(void)
{
    return stats;
}

static HANDLE ThreadAfter(HANDLE previous)
{
    HANDLE next = NULL;
    return nextThread(GetCurrentProcess(), previous, THREAD_QUERY_LIMITED_INFORMATION, 0, 0, &next) >= 0 ? next : NULL;
}

static BOOL OwnThreadsWanted(void)
{
    WCHAR value[2];
    return GetEnvironmentVariableW(FUSION_OWN_THREADS_VARIABLE, value, 2) == 1 && value[0] == L'1';
}

// The walk's "snapshot" is the handle of the thread it is at; hook.c closes the last one.
static HANDLE BeginThreads(DWORD flags, DWORD process)
{
    QueryPerformanceCounter(&started);
    ++stats.lists;
    ownThreads = FALSE;
    if (OwnThreadsWanted())
    {
        if (!nextThread)
            nextThread = (NtGetNextThreadFn)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtGetNextThread");
        HANDLE first = nextThread ? ThreadAfter(NULL) : NULL;
        if (first)
        {
            ownThreads = TRUE;
            return first;
        }
    }
    return CreateToolhelp32Snapshot(flags, process);
}

static BOOL ReadThread(HANDLE thread, LPTHREADENTRY32 entry)
{
    entry->th32OwnerProcessID = GetCurrentProcessId();
    entry->th32ThreadID = GetThreadId(thread);
    return TRUE;
}

static BOOL FirstThread(HANDLE at, LPTHREADENTRY32 entry)
{
    ++stats.threads;
    return ownThreads ? ReadThread(at, entry) : Thread32First(at, entry);
}

static BOOL FollowingThread(HANDLE* at, LPTHREADENTRY32 entry)
{
    BOOL found;
    if (ownThreads)
    {
        HANDLE next = ThreadAfter(*at);
        found = next && ReadThread(next, entry);
        if (found)
        {
            CloseHandle(*at);
            *at = next;
        }
    }
    else
        found = Thread32Next(*at, entry);

    if (found)
        ++stats.threads;
    else
    {
        LARGE_INTEGER now, frequency;
        QueryPerformanceCounter(&now);
        QueryPerformanceFrequency(&frequency);
        stats.milliseconds += 1000.0 * (double)(now.QuadPart - started.QuadPart) / (double)frequency.QuadPart;
    }
    return found;
}

#define CreateToolhelp32Snapshot BeginThreads
#define Thread32First FirstThread
#define Thread32Next(snapshot, entry) FollowingThread(&(snapshot), entry)
#include <hook.c>
