#include "core/FontOverride.h"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <optional>

namespace fusionui::core::fontoverride {
    namespace {
        std::filesystem::path Utf8Path(std::string_view name) {
            return std::filesystem::path(std::u8string_view(reinterpret_cast<const char8_t*>(name.data()), name.size()));
        }

        constexpr std::uint32_t Tag(const char (&s)[5]) {
            return static_cast<std::uint32_t>(static_cast<unsigned char>(s[0])) << 24 | static_cast<std::uint32_t>(static_cast<unsigned char>(s[1])) << 16 |
                   static_cast<std::uint32_t>(static_cast<unsigned char>(s[2])) << 8 | static_cast<unsigned char>(s[3]);
        }

        // A shipped font's file under a value saved before it was renamed (the Cyrillic terminal face took Share Tech
        // Mono's place and could not keep its Reserved Font Name).
        std::string_view ShippedFile(std::string_view value) {
            const auto file = value.substr(kShippedPrefix.size());
            return file == "ShareTechMono-Regular.ttf" ? "FusionTerminalMono-Regular.ttf" : file;
        }
    }

    std::filesystem::path FontDir(const std::filesystem::path& assetDir) {
        return assetDir.parent_path().parent_path().parent_path() / "Interface" / "Fusion" / "Fonts";
    }

    bool IsFontName(std::string_view name) {
        if (name.size() < 5 || name.find_first_of("/\\:") != std::string_view::npos) return false;
        std::string extension(name.substr(name.size() - 4));
        std::ranges::transform(extension, extension.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
        return extension == ".ttf" || extension == ".otf" || extension == ".ttc";
    }

    float ClampScale(double scale) { return std::isfinite(scale) ? std::clamp(static_cast<float>(scale), kMinScale, kMaxScale) : 1.0F; }

    std::vector<std::string> List(const std::filesystem::path& dir) {
        std::vector<std::string> names;
        std::error_code ec;
        for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            const auto utf8 = entry.path().filename().u8string();
            std::string name(utf8.begin(), utf8.end());
            if (IsFontName(name)) names.push_back(std::move(name));
        }
        std::ranges::sort(names);
        return names;
    }

    std::vector<Font> Available(const std::filesystem::path& shippedDir, const std::filesystem::path& playerDir, bool mono) {
        std::vector<Font> fonts;
        std::error_code ec;
        for (const auto& shipped : kShipped)
            if (shipped.mono == mono && std::filesystem::is_regular_file(shippedDir / shipped.file, ec))
                fonts.push_back({std::string(kShippedPrefix) + std::string(shipped.file), std::string(shipped.label)});
        for (auto& name : List(playerDir)) fonts.push_back({name, name});
        return fonts;
    }

    std::string Label(std::string_view value) {
        if (value.starts_with(kShippedPrefix))
            if (const auto shipped = std::ranges::find(kShipped, ShippedFile(value), &ShippedFont::file); shipped != kShipped.end())
                return std::string(shipped->label);
        return std::string(value);
    }

    bool WellFormed(std::span<const char> bytes) {
        // ImGui asserts on anything under 101 bytes and takes the size as an int.
        if (bytes.size() <= 100 || bytes.size() > (std::size_t{256} << 20)) return false;
        const auto u16 = [&](std::size_t at) {
            return static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[at])) << 8 | static_cast<unsigned char>(bytes[at + 1]);
        };
        const auto u32 = [&](std::size_t at) { return u16(at) << 16 | u16(at + 2); };
        const auto sfnt = [](std::uint32_t version) { return version == 0x00010000 || version == Tag("OTTO") || version == Tag("true"); };

        std::size_t base = 0;
        if (u32(0) == Tag("ttcf")) {
            if (u32(8) == 0) return false;
            base = u32(12);  // ImGui loads the collection's first face
            if (base + 12 > bytes.size()) return false;
        }
        if (!sfnt(u32(base))) return false;
        const std::size_t tables = u16(base + 4);
        if (tables == 0 || base + 12 + tables * 16 > bytes.size()) return false;

        // Each table the rasterizer opens, with the bytes of it it reads before checking anything.
        struct Need {
            std::uint32_t tag;
            std::uint32_t minLength;
            bool found = false;
            std::size_t offset = 0, length = 0;
        };
        std::array needs{Need{Tag("cmap"), 4}, Need{Tag("head"), 54}, Need{Tag("hhea"), 36}, Need{Tag("hmtx"), 4},
                         Need{Tag("glyf"), 0}, Need{Tag("loca"), 0}, Need{Tag("CFF "), 4}};
        for (std::size_t i = 0; i < tables; ++i) {
            const auto record = base + 12 + i * 16;
            const std::uint64_t offset = u32(record + 8), length = u32(record + 12);
            if (offset + length > bytes.size()) return false;
            for (auto& need : needs)
                if (need.tag == u32(record) && length >= need.minLength) need = {need.tag, need.minLength, true, offset, length};
        }
        const auto find = [&](const char (&tag)[5]) -> const Need& { return *std::ranges::find(needs, Tag(tag), &Need::tag); };
        const bool outlines = (find("glyf").found && find("loca").found) || find("CFF ").found;
        const auto& cmap = find("cmap");
        if (!cmap.found || !find("head").found || !find("hhea").found || !find("hmtx").found || !outlines) return false;

        // The rasterizer maps characters through the last Unicode encoding (platform 0, or Windows BMP / full) and
        // refuses a font without one, such as a symbol-only font.
        const std::size_t encodings = u16(cmap.offset + 2);
        if (4 + encodings * 8 > cmap.length) return false;
        std::optional<std::uint64_t> subtable;
        for (std::size_t i = 0; i < encodings; ++i) {
            const auto record = cmap.offset + 4 + i * 8;
            const auto platform = u16(record), encoding = u16(record + 2);
            if (platform == 0 || (platform == 3 && (encoding == 1 || encoding == 10))) subtable = u32(record + 4);
        }
        return subtable && *subtable + 4 <= cmap.length;
    }

    bool CoversLatin(std::span<const char> bytes) {
        if (!WellFormed(bytes)) return false;
        ImFontAtlas probe;
        ImFontConfig config;
        config.FontDataOwnedByAtlas = false;
        auto* font = probe.AddFontFromMemoryTTF(const_cast<char*>(bytes.data()), static_cast<int>(bytes.size()), 0.0F, &config);
        return font && CoversLatin([&](char32_t c) { return font->IsGlyphInFont(static_cast<ImWchar>(c)); });
    }

    Choice Resolve(std::string_view name, double scale, const std::filesystem::path& playerDir, const std::filesystem::path& shippedDir) {
        Choice choice{.name = std::string(name), .scale = ClampScale(scale)};
        if (name.empty()) return choice;
        choice.status = Status::Missing;
        std::filesystem::path file;
        if (name.starts_with(kShippedPrefix)) {
            // Only the listed files: the rest of that folder is icons and CJK subsets.
            const auto shipped = std::ranges::find(kShipped, ShippedFile(name), &ShippedFont::file);
            if (shipped == kShipped.end()) return choice;
            file = shippedDir / shipped->file;
        } else {
            if (!IsFontName(name)) return choice;
            file = playerDir / Utf8Path(name);
        }
        std::ifstream stream(file, std::ios::binary);
        if (!stream) return choice;
        const std::vector<char> bytes{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
        choice.status = !WellFormed(bytes) ? Status::Unreadable : !CoversLatin(bytes) ? Status::NoLatin : Status::Applied;
        if (choice.status == Status::Applied) choice.file = file;
        return choice;
    }
}
