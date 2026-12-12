#include "fusionframework/Config.h"
#include <spdlog/spdlog.h>

#include <Windows.h>

#include <algorithm>
#include <format>
#include <regex>
#include <system_error>
#include <unordered_map>

// Win32 handles, never CRT streams: every /MD DLL in the game shares ucrtbase's 512-stream table, and once any
// plugin fills it every fopen/fstream fails and no setting is saved.
namespace fusionframework::config {
namespace {
// Consumer DLLs construct Store with their own copy of its layout, so each store's parsed file and its stamp live here.
// A store destroyed at the same address can leave its entry behind; only the same file at the same stamp may reuse it.
struct Cached {
    std::shared_ptr<const Document> doc;
    std::filesystem::path path;
    std::optional<std::filesystem::file_time_type> stamp;
};
std::mutex cachesMutex;
std::unordered_map<const Store*, Cached> caches;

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

// toml11 locates the error as "<line> | <text>".
std::string ParseProblem(const std::filesystem::path& path, std::string_view action, const std::string& error, std::string_view outcome)
{
    std::smatch line;
    const auto where = std::regex_search(error, line, std::regex(R"((\d+) \|)")) ? " on line " + line[1].str() : std::string{};
    return std::format("{} couldn't {} your settings: {} has an error{}. Fix or delete the file to reset it; {}.",
                       Utf8(path.stem()), action, Utf8(path.filename()), where, outcome);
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
}

std::optional<std::string> ReadFile(const std::filesystem::path& path)
{
    bool unreadable = false;
    return Read(path, unreadable);
}

// Other threads parse the file at any moment, so it is replaced in one step rather than rewritten.
bool WriteFile(const std::filesystem::path& path, std::string_view text)
{
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    auto temp = path;
    temp += L".tmp";
    const HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        spdlog::error("config: could not create {} (error {})", Utf8(temp), Describe(GetLastError()));
        return false;
    }
    DWORD written = 0;
    const bool ok = ::WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) && written == text.size();
    const auto code = GetLastError();
    CloseHandle(file);
    if (!ok) {
        spdlog::error("config: could not write {} (error {})", Utf8(temp), Describe(code));
        DeleteFileW(temp.c_str());
        return false;
    }
    if (!MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        spdlog::error("config: could not replace {} (error {})", Utf8(path), Describe(GetLastError()));
        DeleteFileW(temp.c_str());
        return false;
    }
    return true;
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
        if (!std::filesystem::exists(path_, error) && !error && WriteFile(path_, shipped_))
            spdlog::info("config: wrote default settings to {}", Utf8(path_));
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
    const auto now = std::chrono::steady_clock::now();
    std::uint64_t generation;
    {
        std::scoped_lock lock(cacheMutex_, cachesMutex);
        const auto known = caches.find(this);
        if (known != caches.end() && now - cachedAt_ < std::chrono::seconds(1)) return known->second.doc;
        generation = cacheGeneration_;
    }
    // Game threads call this every frame: past the 1 s window only a timestamp check, not a read and parse.
    std::error_code stampError;
    const auto stamp = std::filesystem::last_write_time(path_, stampError);
    if (!stampError) {
        std::scoped_lock lock(cacheMutex_, cachesMutex);
        const auto known = caches.find(this);
        if (known != caches.end() && generation == cacheGeneration_ && known->second.stamp == stamp && known->second.path == path_) {
            cachedAt_ = now;
            return known->second.doc;
        }
    }
    EnsureCurrent();
    bool unreadable = false;
    std::optional<std::string> text;
    {
        std::lock_guard lock(fileMutex_);
        text = Read(path_, unreadable);
    }
    if (unreadable) {
        // A file locked at this read keeps the last good parse, unstamped, so it is read again after the window
        // instead of the defaults being cached under the file's real stamp.
        std::scoped_lock lock(cacheMutex_, cachesMutex);
        if (const auto known = caches.find(this); known != caches.end() && generation == cacheGeneration_) {
            cachedAt_            = now;
            known->second.stamp = std::nullopt;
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
    }
    auto shared = std::make_shared<const Document>(std::move(doc));
    std::scoped_lock lock(cacheMutex_, cachesMutex);
    // An Update() since the read means `doc` may be stale; don't cache it.
    if (generation == cacheGeneration_) {
        cachedAt_ = now;
        // Stamped before the read, so a write that lands during it is read again next time.
        caches[this] = { shared, path_, stampError || unreadable ? std::nullopt : std::optional{ stamp } };
    }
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
        Report(path_, std::format("{} couldn't save your settings: {} could not be read. Close any program using it and check it is not blocked.",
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
    const bool written = WriteFile(path_, serialized);
    if (written) Clear(path_, false);
    else Report(path_, std::format("{} couldn't save your settings to {}. Check the file and its folder are not read-only.",
                                   Utf8(path_.stem()), Utf8(path_)), false);
    std::scoped_lock cacheLock(cacheMutex_, cachesMutex);
    caches.erase(this);
    ++cacheGeneration_;
    return written;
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
    const bool written = WriteFile(path_, shipped_);
    if (written) {
        spdlog::info("config: reset {} to its defaults", Utf8(path_));
        Clear(path_, false);
    }
    std::scoped_lock cacheLock(cacheMutex_, cachesMutex);
    caches.erase(this);
    ++cacheGeneration_;
    return written;
}
}
