#include "core/UiColorFiles.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <fstream>
#include <system_error>

namespace fusionui::uicolors {
    std::optional<ImU32> ParseColor(Role role, std::string_view text) {
        if (text.empty() || text == "auto") return 0;
        if (text.starts_with('#')) text.remove_prefix(1);
        const bool background = role == Role::Background;
        if (text.size() != 6 && !(background && text.size() == 8)) return std::nullopt;
        std::array<ImU32, 4> bytes{0, 0, 0, background ? static_cast<ImU32>(std::lround(kPlainOpacity * 255)) : 255};
        for (std::size_t i = 0; i < text.size(); ++i) {
            const char c = text[i];
            const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (digit < 0) return std::nullopt;
            bytes[i / 2] = i % 2 ? bytes[i / 2] << 4 | static_cast<ImU32>(digit) : static_cast<ImU32>(digit);
        }
        return IM_COL32(bytes[0], bytes[1], bytes[2], std::max<ImU32>(bytes[3], 1));
    }

    std::string FormatColor(Role role, ImU32 color) {
        if (!color) return "auto";
        auto text = std::format("{:02X}{:02X}{:02X}", color >> IM_COL32_R_SHIFT & 0xFF, color >> IM_COL32_G_SHIFT & 0xFF, color >> IM_COL32_B_SHIFT & 0xFF);
        if (role == Role::Background) text += std::format("{:02X}", color >> IM_COL32_A_SHIFT & 0xFF);
        return text;
    }

    float Contrast(ImU32 a, ImU32 b) {
        const auto luminance = [](ImU32 c) {
            const auto channel = [&](int shift) {
                const float v = static_cast<float>(c >> shift & 0xFF) / 255;
                return v <= 0.04045F ? v / 12.92F : std::pow((v + 0.055F) / 1.055F, 2.4F);
            };
            return 0.2126F * channel(IM_COL32_R_SHIFT) + 0.7152F * channel(IM_COL32_G_SHIFT) + 0.0722F * channel(IM_COL32_B_SHIFT);
        };
        const float x = luminance(a), y = luminance(b);
        return (std::max(x, y) + 0.05F) / (std::min(x, y) + 0.05F);
    }
}

namespace fusionui::uicolors::files {
    namespace {
        constexpr std::size_t kMaxBytes = 4096, kMaxName = 40, kMaxFiles = 200;

        std::string_view Trim(std::string_view text) {
            const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r'; };
            while (!text.empty() && space(text.front())) text.remove_prefix(1);
            while (!text.empty() && space(text.back())) text.remove_suffix(1);
            return text;
        }

        std::filesystem::path PathOf(const std::filesystem::path& dir, std::string_view name) {
            return dir / std::u8string(reinterpret_cast<const char8_t*>(name.data()), name.size()).append(u8".toml");
        }

        // ImGui text must be UTF-8, and path::u8string throws on a file name with a broken surrogate.
        std::optional<std::string> NameOf(const std::filesystem::path& file) {
            try {
                const auto text = file.stem().u8string();
                return std::string(reinterpret_cast<const char*>(text.data()), text.size());
            } catch (const std::exception&) {
                return std::nullopt;
            }
        }
    }

    std::optional<Scheme> Parse(std::string_view text) {
        if (text.size() > kMaxBytes) return std::nullopt;
        if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
        Scheme scheme{};
        bool any = false;
        while (!text.empty()) {
            const auto end = std::min(text.find('\n'), text.size());
            const auto line = Trim(text.substr(0, end));
            text.remove_prefix(std::min(end + 1, text.size()));
            const auto equals = line.find('=');
            if (equals == std::string_view::npos) continue;
            const auto key = std::ranges::find(kKeys, Trim(line.substr(0, equals)));
            if (key == kKeys.end()) continue;
            auto value = Trim(line.substr(equals + 1));
            if (value.empty() || value.front() != '"') return std::nullopt;
            value.remove_prefix(1);
            const auto close = value.find('"');
            if (close == std::string_view::npos) return std::nullopt;
            const auto index = static_cast<std::size_t>(key - kKeys.begin());
            const auto color = ParseColor(static_cast<Role>(index), value.substr(0, close));
            if (!color) return std::nullopt;
            scheme[index] = *color;
            any = true;
        }
        return any ? std::optional(scheme) : std::nullopt;
    }

    std::string Format(const Scheme& scheme) {
        std::string out = std::format("[{}]\n", kSection);
        for (std::size_t i = 0; i < kRoles; ++i) out += std::format("{} = \"{}\"\n", kKeys[i], FormatColor(static_cast<Role>(i), scheme[i]));
        return out;
    }

    bool ValidName(std::string_view name) {
        if (name.empty() || name.size() > kMaxName || name.front() == ' ' || name.back() == ' ' || name.front() == '.' || name.back() == '.') return false;
        if (std::ranges::any_of(name, [](unsigned char c) { return c < 0x20 || c == 0x7F || std::string_view("<>:\"/\\|?*").contains(static_cast<char>(c)); }))
            return false;
        std::string device(name.substr(0, name.find('.')));
        std::ranges::transform(device, device.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        if (device == "CON" || device == "PRN" || device == "AUX" || device == "NUL") return false;
        return !(device.size() == 4 && (device.starts_with("COM") || device.starts_with("LPT")) && std::isdigit(static_cast<unsigned char>(device[3])));
    }

    std::vector<Entry> List(const std::filesystem::path& dir, const std::function<void(std::string_view, std::string_view)>& skipped) {
        std::vector<Entry> out;
        std::error_code error;
        for (std::filesystem::directory_iterator it(dir, error), end; !error && it != end && out.size() < kMaxFiles; it.increment(error)) {
            std::error_code ignored;
            if (!it->is_regular_file(ignored) || it->path().extension() != L".toml") continue;
            const auto name = NameOf(it->path());
            if (!name) {
                skipped("?", "its file name is not valid text");
                continue;
            }
            std::ifstream file(it->path(), std::ios::binary);
            std::string text(kMaxBytes + 1, '\0');
            file.read(text.data(), static_cast<std::streamsize>(text.size()));
            text.resize(static_cast<std::size_t>(std::max<std::streamsize>(file.gcount(), 0)));
            if (const auto scheme = Parse(text)) out.push_back({*name, *scheme});
            else skipped(*name, "not a color scheme");
        }
        std::ranges::sort(out, {}, &Entry::name);
        return out;
    }

    bool Write(const std::filesystem::path& dir, std::string_view name, const Scheme& scheme) {
        if (!ValidName(name)) return false;
        std::error_code error;
        std::filesystem::create_directories(dir, error);
        std::ofstream file(PathOf(dir, name), std::ios::binary | std::ios::trunc);
        file << Format(scheme);
        file.close();
        return file.good();
    }

    bool Rename(const std::filesystem::path& dir, std::string_view from, std::string_view to) {
        std::error_code error;
        if (!ValidName(to) || std::filesystem::exists(PathOf(dir, to), error)) return false;
        std::filesystem::rename(PathOf(dir, from), PathOf(dir, to), error);
        return !error;
    }

    bool Remove(const std::filesystem::path& dir, std::string_view name) {
        std::error_code error;
        return std::filesystem::remove(PathOf(dir, name), error) && !error;
    }
}
