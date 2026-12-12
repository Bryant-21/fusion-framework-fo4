#pragma once
// Inline: spdlog's default logger is per module, so it must be created in the plugin that logs.
#include "fusionframework/CriticalSyncLogger.h"
#include "fusionframework/Paths.h"

#include <spdlog/async.h>
#include <spdlog/sinks/rotating_file_sink.h>

#include <algorithm>
#include <limits>
#include <memory>
#include <string>
#include <string_view>

extern "C" __declspec(dllimport) unsigned long __stdcall GetShortPathNameW(const wchar_t*, wchar_t*, unsigned long);

namespace fusionframework::log {
// This launch plus the nine before it.
inline constexpr std::size_t kKeptRuns = 10;

// <F4SE log folder>/<plugin>.log, like every F4SE plugin.
inline std::filesystem::path FilePath(std::string_view plugin)
{
    return paths::LogDir() / (std::string{plugin} + ".log");
}

// spdlog here opens narrow names in the ANSI code page, which a Documents folder with other characters (a CJK user
// name on a Western locale) does not fit: that folder opens through its 8.3 short name. Empty when the volume makes none.
inline std::string OpenableName(std::string_view plugin)
{
    const auto file = FilePath(plugin);
    if (auto name = paths::AnsiName(file); !name.empty()) return name;
    const auto dir = file.parent_path();
    std::wstring shortDir(::GetShortPathNameW(dir.c_str(), nullptr, 0), L'\0');
    if (shortDir.empty() || ::GetShortPathNameW(dir.c_str(), shortDir.data(), static_cast<unsigned long>(shortDir.size())) + 1 != shortDir.size())
        return {};
    shortDir.pop_back();
    return paths::AnsiName(std::filesystem::path(shortDir) / file.filename());
}

// Opens <plugin>.log fresh each launch; earlier runs move to <plugin>.1.log ... <plugin>.9.log. Null when the log
// folder has no name spdlog can open.
inline std::shared_ptr<spdlog::sinks::rotating_file_sink_mt> FileSink(std::string_view plugin)
{
    constexpr auto maxSize = std::numeric_limits<std::size_t>::max();
    const auto name = OpenableName(plugin);
    return name.empty() ? nullptr : std::make_shared<spdlog::sinks::rotating_file_sink_mt>(name, maxSize, kKeptRuns - 1, true);
}

// Default spdlog logger writing FileSink(plugin). Async: the logging thread only enqueues, one worker per plugin
// writes, and a full queue drops its oldest lines rather than stalling the game. syncCritical: critical lines are
// written before the call returns instead (CriticalSyncLogger).
inline void Init(std::string_view plugin, spdlog::level::level_enum level = spdlog::level::info, bool syncCritical = false)
{
    const auto flushLevel = std::min(level, spdlog::level::info);
    // Again (a settings reload): reopening would rotate the file this logger is writing.
    if (const auto current = spdlog::default_logger(); current && current->name() == plugin) {
        current->set_level(level);
        current->flush_on(flushLevel);
        return;
    }
    if (!spdlog::thread_pool()) spdlog::init_thread_pool(8192, 1);
    const auto file = FileSink(plugin);
    // Unlogged beats a plugin that fails to load.
    if (!file) return;
    auto queue = std::make_shared<spdlog::async_logger>(std::string{plugin}, file, spdlog::thread_pool(),
        spdlog::async_overflow_policy::overrun_oldest);
    queue->flush_on(flushLevel);
    std::shared_ptr<spdlog::logger> log = queue;
    if (syncCritical) {
        queue->set_level(spdlog::level::trace);
        log = std::make_shared<CriticalSyncLogger>(std::string{plugin}, file, std::move(queue));
    }
    log->set_level(level);
    log->flush_on(flushLevel);
    spdlog::set_default_logger(std::move(log));
}
}
