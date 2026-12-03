#include "fusionframework/Config.h"
#include <spdlog/spdlog.h>

#include <Windows.h>

#include <fstream>
#include <sstream>
#include <system_error>
#include <unordered_map>

namespace fusionframework::config {
namespace {
// Consumer DLLs construct Store with their own copy of its layout, so the stamp of each cached file lives here.
std::mutex stampMutex;
std::unordered_map<const Store*, std::filesystem::file_time_type> stamps;
}

std::optional<std::string> ReadFile(const std::filesystem::path& path)
{
    try {
        if (!std::filesystem::exists(path)) return std::nullopt;
        std::ifstream in(path, std::ios::binary);
        std::ostringstream buf;
        buf << in.rdbuf();
        return buf.str();
    } catch (const std::exception& e) {
        spdlog::error("config: failed to read {} ({}); using defaults", path.string(), e.what());
        return std::nullopt;
    }
}

// Other threads parse the file at any moment, so it is replaced in one step rather than rewritten.
bool WriteFile(const std::filesystem::path& path, std::string_view text)
{
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    auto temp = path;
    temp += L".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        if (!out) {
            spdlog::error("config: could not write {}", temp.string());
            return false;
        }
    }
    if (!MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        spdlog::error("config: could not replace {} (error {})", path.string(), GetLastError());
        std::filesystem::remove(temp, error);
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
        if (!std::filesystem::exists(path_) && WriteFile(path_, shipped_))
            spdlog::info("config: wrote default settings to {}", path_.string());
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
    const auto now = std::chrono::steady_clock::now();
    std::uint64_t generation;
    {
        std::lock_guard lock(cacheMutex_);
        if (cached_ && now - cachedAt_ < std::chrono::seconds(1)) return *cached_;
        generation = cacheGeneration_;
    }
    // Game threads call this every frame: past the 1 s window only a timestamp check, not a read and parse.
    std::error_code stampError;
    const auto stamp = std::filesystem::last_write_time(path_, stampError);
    if (!stampError) {
        std::scoped_lock lock(cacheMutex_, stampMutex);
        const auto known = stamps.find(this);
        if (cached_ && generation == cacheGeneration_ && known != stamps.end() && known->second == stamp) {
            cachedAt_ = now;
            return *cached_;
        }
    }
    std::string error;
    auto doc = Document::TryParse(ReadText(), &error, path_.filename().string());
    if (!error.empty()) {
        spdlog::error("config: {} is not valid TOML; using defaults\n{}", path_.string(), error);
        doc = Document::Parse(shipped_, "shipped defaults");
    }
    std::lock_guard lock(cacheMutex_);
    // An Update() since the read means `doc` may be stale; don't cache it.
    if (generation == cacheGeneration_) {
        cached_ = doc;
        cachedAt_ = now;
        // Stamped before the read, so a write that lands during it is read again next time.
        const std::scoped_lock stampLock(stampMutex);
        if (stampError) stamps.erase(this);
        else stamps[this] = stamp;
    }
    return doc;
}

bool Store::Update(const std::function<void(Document&)>& edit)
{
    EnsureCurrent();
    std::lock_guard lock(fileMutex_);
    std::string error;
    auto doc = Document::TryParse(ReadFile(path_).value_or(std::string{ shipped_ }), &error, path_.filename().string());
    if (!error.empty()) {
        spdlog::error("config: not saving over {}; fix the TOML error first\n{}", path_.string(), error);
        return false;
    }
    edit(doc);
    const bool written = WriteFile(path_, doc.Serialize());
    std::lock_guard cacheLock(cacheMutex_);
    cached_.reset();
    ++cacheGeneration_;
    return written;
}

bool Store::Reset()
{
    EnsureCurrent();
    std::lock_guard lock(fileMutex_);
    const bool written = WriteFile(path_, shipped_);
    if (written) spdlog::info("config: reset {} to its defaults", path_.string());
    std::lock_guard cacheLock(cacheMutex_);
    cached_.reset();
    ++cacheGeneration_;
    return written;
}
}
