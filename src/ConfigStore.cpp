#include "fusionframework/Config.h"
#include "ConfigText.h"
#include <spdlog/spdlog.h>

#include <Windows.h>

#include <algorithm>
#include <format>
#include <regex>
#include <system_error>
#include <unordered_map>

namespace configtext {
namespace {
std::string (*translate)(std::string_view english){};
}
void SetTranslator(std::string (*text)(std::string_view english)) { translate = text; }
std::string Text(std::string_view english) { return translate ? translate(english) : std::string{ english }; }
}

// Win32 handles, never CRT streams: every /MD DLL in the game shares ucrtbase's 512-stream table, and once any
// plugin fills it every fopen/fstream fails and no setting is saved.
namespace fusionframework::config {
namespace {
// Consumer DLLs construct Store with their own copy of its layout, so each store's parsed file lives here.
// A store destroyed at the same address can leave its entry behind.
struct Cached {
    std::shared_ptr<const Document> doc;
    std::filesystem::path path;
    std::optional<std::chrono::steady_clock::time_point> readAgain;
};
std::mutex cachesMutex;
std::unordered_map<const Store*, Cached> caches;
std::uint64_t revision = 0;

// Every store of `path`, or of any file, reads it again. Plugins spell the folder differently, so the name decides.
void Outdate(const std::filesystem::path* path)
{
    std::lock_guard lock(cachesMutex);
    ++revision;
    for (auto& [store, cached] : caches)
        if (!path || _wcsicmp(cached.path.filename().c_str(), path->filename().c_str()) == 0)
            cached.readAgain = std::chrono::steady_clock::time_point{};
}

std::string Describe(DWORD code)
{
    return std::to_string(code) + ": " + std::system_category().message(static_cast<int>(code));
}

struct Reported {
    Problem problem;
    bool parse = false;
    bool shown = false;
};
std::mutex problemsMutex;
std::vector<Reported> problems;

void Report(const std::filesystem::path& path, std::string text, bool parse)
{
    std::lock_guard lock(problemsMutex);
    const auto known = std::ranges::find(problems, path, [](const Reported& entry) { return entry.problem.path; });
    if (known != problems.end() && known->problem.text == text) return;
    spdlog::error("config: {}", text);
    if (known != problems.end()) problems.erase(known);
    problems.push_back({ { path, std::move(text) }, parse, false });
}

void Clear(const std::filesystem::path& path, bool parseOnly)
{
    std::lock_guard lock(problemsMutex);
    std::erase_if(problems, [&](const Reported& entry) { return entry.problem.path == path && (!parseOnly || entry.parse); });
}

template <class... Args>
std::string ConfigFormat(std::string_view pattern, const Args&... args)
{
    try {
        return std::vformat(configtext::Text(pattern), std::make_format_args(args...));
    } catch (const std::format_error&) {
        return std::vformat(pattern, std::make_format_args(args...));
    }
}

// toml11 locates the error as "<line> | <text>".
std::string ParseProblem(const std::filesystem::path& path, std::string_view action, const std::string& error, std::string_view outcome)
{
    std::smatch line;
    const auto where = std::regex_search(error, line, std::regex(R"((\d+) \|)")) ? ConfigFormat(" on line {}", line[1].str()) : std::string{};
    return ConfigFormat("{} couldn't {} your settings: {} has an error{}. Fix or delete the file to reset it; {}.",
                       Utf8(path.stem()), configtext::Text(action), Utf8(path.filename()), where, configtext::Text(outcome));
}

// nullopt when the file is missing, and also with `unreadable` set when it is there but could not be read.
std::optional<std::string> Read(const std::filesystem::path& path, bool& unreadable)
{
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        const auto code = GetLastError();
        if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND) return std::nullopt;
        unreadable = true;
        spdlog::error("config: could not open {} (error {})", Utf8(path), Describe(code));
        return std::nullopt;
    }
    std::string text;
    LARGE_INTEGER size{};
    DWORD read = 0;
    bool ok = GetFileSizeEx(file, &size) && size.QuadPart < MAXDWORD;
    if (ok) {
        text.resize(static_cast<std::size_t>(size.QuadPart));
        ok = ::ReadFile(file, text.data(), static_cast<DWORD>(text.size()), &read, nullptr) && read == text.size();
    }
    const auto code = GetLastError();
    CloseHandle(file);
    if (!ok) {
        unreadable = true;
        spdlog::error("config: could not read {} (error {})", Utf8(path), Describe(code));
        return std::nullopt;
    }
    return text;
}

// Explorer, a mod manager or an archive can leave the file marked read-only, and Windows then refuses to replace it.
void ClearReadOnly(const std::filesystem::path& path)
{
    const auto attributes = GetFileAttributesW(path.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_READONLY))
        SetFileAttributesW(path.c_str(), attributes & ~FILE_ATTRIBUTE_READONLY);
}

// The Win32 error, ERROR_SUCCESS when written. Other threads parse the file at any moment, so it is replaced in one
// step rather than rewritten.
DWORD Replace(const std::filesystem::path& path, std::string_view text)
{
    auto temp = path;
    temp += L".tmp";
    ClearReadOnly(temp);
    const HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return GetLastError();
    DWORD written = 0;
    DWORD code = ::WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) ? ERROR_SUCCESS : GetLastError();
    if (code == ERROR_SUCCESS && written != text.size()) code = ERROR_DISK_FULL;
    CloseHandle(file);
    if (code == ERROR_SUCCESS && !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        code = GetLastError();
    if (code != ERROR_SUCCESS) DeleteFileW(temp.c_str());
    return code;
}

// For a file that can be written but not replaced: a program holds it open, or its folder takes no new files. The lock
// fails a read that lands in between, and Read's callers then keep their last parse.
DWORD Rewrite(const std::filesystem::path& path, std::string_view text)
{
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return GetLastError();
    const auto size = static_cast<DWORD>(text.size());
    const auto resize = [&] {
        LARGE_INTEGER end{};
        end.QuadPart = size;
        return SetFilePointerEx(file, end, nullptr, FILE_BEGIN) && SetEndOfFile(file);
    };
    OVERLAPPED whole{};
    LARGE_INTEGER old{};
    DWORD written = 0;
    // A longer text gets its room before any old byte goes, so a full disk leaves the file as it was.
    const bool ok = LockFileEx(file, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, MAXDWORD, MAXDWORD, &whole) &&
                    GetFileSizeEx(file, &old) && (old.QuadPart >= size || resize()) &&
                    SetFilePointerEx(file, {}, nullptr, FILE_BEGIN) &&
                    ::WriteFile(file, text.data(), size, &written, nullptr) && resize();
    const DWORD code = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(file);
    return code;
}

bool InUse(DWORD code) { return code == ERROR_SHARING_VIOLATION || code == ERROR_LOCK_VIOLATION; }

DWORD Save(const std::filesystem::path& path, std::string_view text)
{
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    ClearReadOnly(path);
    // A virus scanner or cloud sync lets go within moments.
    for (int tries = 5;; Sleep(20)) {
        auto code = Replace(path, text);
        if (code == ERROR_ACCESS_DENIED || InUse(code)) {
            const auto inPlace = Rewrite(path, text);
            if (inPlace != ERROR_FILE_NOT_FOUND) code = inPlace;
        }
        if (code == ERROR_SUCCESS) {
            Outdate(&path);
            return code;
        }
        if (--tries == 0 || !(code == ERROR_ACCESS_DENIED || InUse(code))) {
            spdlog::error("config: could not write {} (error {})", Utf8(path), Describe(code));
            return code;
        }
    }
}

// Every mod's archive holds its settings file, so an update puts the defaults over the player's. No archive holds this copy.
std::filesystem::path KeptPath(const std::filesystem::path& path)
{
    return path.parent_path() / L"FusionUI" / L"LastSettings" / path.filename();
}

// `shipped` is empty for another mod's file, which that mod keeps itself.
void Keep(const std::filesystem::path& path, std::string_view shipped, std::string_view text)
{
    if (shipped.empty()) return;
    const auto kept = KeptPath(path);
    std::error_code error;
    if (text == shipped) {
        std::filesystem::remove(kept, error);
        return;
    }
    if (ReadFile(kept) == text) return;
    std::filesystem::create_directories(kept.parent_path(), error);
    if (const auto code = Replace(kept, text); code != ERROR_SUCCESS)
        spdlog::warn("config: could not keep a copy of {} for the next update (error {})", Utf8(path), Describe(code));
}

std::string SaveProblem(const std::filesystem::path& path, DWORD code)
{
    const std::string_view english =
        InUse(code) ? "{0} couldn't save your settings: another program has {1} open. Close it, then change the setting again."
        : code == ERROR_DISK_FULL || code == ERROR_HANDLE_DISK_FULL ? "{0} couldn't save your settings: the disk is full. The file is {1}."
        : "{0} couldn't save your settings: Windows did not let the game write {1} (error {2}). Allow Fallout4.exe in your antivirus "
          "and check that your Windows user may change this file. The read-only box on a folder has no effect.";
    const auto mod = Utf8(path.stem()), file = Utf8(path);
    const auto fields = std::make_format_args(mod, file, code);
    try {
        return std::vformat(configtext::Text(english), fields);
    } catch (const std::format_error&) {
        return std::vformat(english, fields);
    }
}
}

std::optional<std::string> ReadFile(const std::filesystem::path& path)
{
    bool unreadable = false;
    return Read(path, unreadable);
}

bool WriteFile(const std::filesystem::path& path, std::string_view text)
{
    return Save(path, text) == ERROR_SUCCESS;
}

Store::Store(std::filesystem::path path, std::string_view shipped) :
    path_(std::move(path)), shipped_(shipped)
{
    // xmake's utils.bin2c ends embedded files with a 0x00 that callers pass along with sizeof().
    while (!shipped_.empty() && shipped_.back() == '\0') shipped_.remove_suffix(1);
}

void Store::EnsureCurrent()
{
    std::call_once(ensured_, [this] {
        std::lock_guard lock(fileMutex_);
        std::error_code error;
        if (!std::filesystem::exists(path_, error)) {
            if (error) return;
            if (WriteFile(path_, shipped_)) spdlog::info("config: wrote default settings to {}", Utf8(path_));
            Keep(path_, shipped_, shipped_);  // deleting the file is how players reset it
        } else if (!shipped_.empty() && ReadFile(path_) == shipped_) {
            const auto kept = ReadFile(KeptPath(path_));
            if (!kept) return;
            std::string invalid;
            Document::TryParse(*kept, &invalid);
            if (invalid.empty() && WriteFile(path_, *kept))
                spdlog::info("config: {} held the default settings, as after an update; put your last settings back", Utf8(path_));
        }
    });
}

std::string Store::ReadText()
{
    EnsureCurrent();
    std::lock_guard lock(fileMutex_);
    return ReadFile(path_).value_or(std::string{ shipped_ });
}

Document Store::Load()
{
    return *LoadShared();
}

std::shared_ptr<const Document> Store::LoadShared()
{
    EnsureCurrent();
    const auto now = std::chrono::steady_clock::now();
    std::uint64_t seen;
    {
        std::scoped_lock lock(cacheMutex_, cachesMutex);
        const auto known = caches.find(this);
        // Game threads call this every frame and the disk can take seconds to answer, so it is never asked whether the
        // file changed: saves and Reload() say so.
        if (known != caches.end() && cachedAt_ != decltype(cachedAt_){} && (!known->second.readAgain || now < *known->second.readAgain))
            return known->second.doc;
        seen = revision;
    }
    bool unreadable = false;
    std::optional<std::string> text;
    {
        std::lock_guard lock(fileMutex_);
        text = Read(path_, unreadable);
    }
    if (unreadable) {
        // A file locked at this read keeps the last good parse and is read again after a second.
        std::scoped_lock lock(cacheMutex_, cachesMutex);
        if (const auto known = caches.find(this); known != caches.end() && known->second.path == path_) {
            cachedAt_ = now;
            known->second.readAgain = now + std::chrono::seconds(1);
            return known->second.doc;
        }
    }
    std::string error;
    auto doc = Document::TryParse(text.value_or(std::string{ shipped_ }), &error, Utf8(path_.filename()));
    if (!error.empty()) {
        spdlog::error("config: {} is not valid TOML; using defaults\n{}", Utf8(path_), error);
        Report(path_, ParseProblem(path_, "read", error, "until then the defaults are used"), true);
        doc = Document::Parse(shipped_, "shipped defaults");
    } else {
        Clear(path_, true);
        if (text) {
            std::lock_guard lock(fileMutex_);
            Keep(path_, shipped_, *text);
        }
    }
    auto shared = std::make_shared<const Document>(std::move(doc));
    std::scoped_lock lock(cacheMutex_, cachesMutex);
    cachedAt_ = now;
    auto& cached = caches[this] = { shared, path_, std::nullopt };
    if (unreadable) cached.readAgain = now + std::chrono::seconds(1);
    // A save since the read means `doc` may be stale.
    else if (seen != revision) cached.readAgain = now;
    return shared;
}

bool Store::Update(const std::function<void(Document&)>& edit)
{
    EnsureCurrent();
    std::lock_guard lock(fileMutex_);
    bool unreadable = false;
    const auto text = Read(path_, unreadable);
    // A scanner holding the file can fail the read and let go before the rename; saving the shipped defaults plus
    // this edit then would reset every other setting.
    if (unreadable) {
        spdlog::error("config: not saving over {}; it could not be read", Utf8(path_));
        Report(path_, ConfigFormat("{} couldn't save your settings: {} could not be read. Close any program using it and check it is not blocked.",
                                  Utf8(path_.stem()), Utf8(path_.filename())), false);
        return false;
    }
    std::string error;
    auto doc = Document::TryParse(text.value_or(std::string{ shipped_ }), &error, Utf8(path_.filename()));
    if (!error.empty()) {
        spdlog::error("config: not saving over {}; fix the TOML error first\n{}", Utf8(path_), error);
        Report(path_, ParseProblem(path_, "save", error, "changes are not kept until then"), true);
        return false;
    }
    edit(doc);
    std::string serialized;
    try {
        serialized = doc.Serialize();
    } catch (const std::exception& what) {
        spdlog::error("config: not saving {}; the edited settings could not be written as TOML: {}", Utf8(path_), what.what());
        return false;
    }
    const auto code = Save(path_, serialized);
    const bool written = code == ERROR_SUCCESS;
    if (written) {
        Clear(path_, false);
        Keep(path_, shipped_, serialized);
    } else {
        Report(path_, SaveProblem(path_, code), false);
    }
    return written;
}

void Reload() { Outdate(nullptr); }

std::uint64_t Revision()
{
    std::lock_guard lock(cachesMutex);
    return revision;
}

std::vector<Problem> Problems()
{
    std::lock_guard lock(problemsMutex);
    std::vector<Problem> all;
    for (const auto& entry : problems) all.push_back(entry.problem);
    return all;
}

std::vector<Problem> TakeUnshownProblems()
{
    std::lock_guard lock(problemsMutex);
    std::vector<Problem> unshown;
    for (auto& entry : problems)
        if (!std::exchange(entry.shown, true)) unshown.push_back(entry.problem);
    return unshown;
}

bool Store::Reset()
{
    EnsureCurrent();
    std::lock_guard lock(fileMutex_);
    const auto code = Save(path_, shipped_);
    const bool written = code == ERROR_SUCCESS;
    if (written) {
        spdlog::info("config: reset {} to its defaults", Utf8(path_));
        Clear(path_, false);
        Keep(path_, shipped_, shipped_);
    } else {
        Report(path_, SaveProblem(path_, code), false);
    }
    std::scoped_lock cacheLock(cacheMutex_, cachesMutex);
    caches.erase(this);
    ++cacheGeneration_;
    return written;
}
}
