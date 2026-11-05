#include "kit/PadArt.h"
#include "core/PadGlyphShape.h"
#include "fusionui/Paths.h"

#include <d3d11.h>
#include <stb_image.h>

#include <array>
#include <vector>

namespace fusionui::common {
    void BindMipSampler(const ImDrawList*, const ImDrawCmd*);  // kit/ImageModes.cpp
}

namespace fusionui::common::padart {
    namespace {
        using Set = std::array<Texture, FUSIONUI_PAD_COUNT>;
        struct Store {
            ID3D11Device* device{};
            std::array<Set, 2> sets;  // Xbox, PlayStation
            Set hudArt, hudLight;     // PlayStation in HUD colour: the art under it, and its light parts as a white mask
            std::array<Texture, 2> outlines;  // Xbox, PlayStation
        };
        Store& Current() { static Store store; return store; }

        // Hint glyphs draw the art at a fifth of its size or less, so it carries a full mip chain (alpha-weighted, so
        // the transparent surround never darkens the edge).
        std::optional<Texture> LoadMipmapped(ID3D11Device* device, const std::filesystem::path& file, bool lightMask = false) {
            std::FILE* in{};
            if (_wfopen_s(&in, file.c_str(), L"rb") || !in) return std::nullopt;
            int w{}, h{}, channels{};
            auto* pixels = stbi_load_from_file(in, &w, &h, &channels, 4);
            std::fclose(in);
            if (!pixels) return std::nullopt;
            const int inkW = w, inkH = h;
            w = core::padglyph::PaddedExtent(inkW);
            h = core::padglyph::PaddedExtent(inkH);
            std::vector<std::vector<std::uint8_t>> levels{std::vector<std::uint8_t>(static_cast<std::size_t>(w) * h * 4)};
            for (int y = 0; y < inkH; ++y)
                std::copy_n(pixels + static_cast<std::size_t>(y) * inkW * 4, static_cast<std::size_t>(inkW) * 4,
                            levels[0].data() + (static_cast<std::size_t>(y + core::padglyph::PadOffset(inkH)) * w + core::padglyph::PadOffset(inkW)) * 4);
            stbi_image_free(pixels);
            if (lightMask)
                for (std::size_t i = 0; i < levels[0].size(); i += 4) {
                    auto* p = &levels[0][i];
                    const float share = core::padglyph::LightShare((0.2126F * p[0] + 0.7152F * p[1] + 0.0722F * p[2]) / 255.0F);
                    p[3] = static_cast<std::uint8_t>(p[3] * share + 0.5F);
                    p[0] = p[1] = p[2] = 255;
                }
            std::vector<std::pair<int, int>> sizes{{w, h}};
            while (sizes.back().first > 1 || sizes.back().second > 1) {
                const auto [pw, ph] = sizes.back();
                const int nw = std::max(1, pw / 2), nh = std::max(1, ph / 2);
                const auto& src = levels.back();
                std::vector<std::uint8_t> dst(static_cast<std::size_t>(nw) * nh * 4);
                for (int y = 0; y < nh; ++y)
                    for (int x = 0; x < nw; ++x) {
                        float rgb[3]{}, alpha = 0;
                        for (int dy = 0; dy < 2; ++dy)
                            for (int dx = 0; dx < 2; ++dx) {
                                const auto* p = &src[(static_cast<std::size_t>(std::min(y * 2 + dy, ph - 1)) * pw + std::min(x * 2 + dx, pw - 1)) * 4];
                                const float a = p[3];
                                for (int c = 0; c < 3; ++c) rgb[c] += p[c] * a;
                                alpha += a;
                            }
                        auto* q = &dst[(static_cast<std::size_t>(y) * nw + x) * 4];
                        for (int c = 0; c < 3; ++c) q[c] = static_cast<std::uint8_t>(alpha > 0 ? rgb[c] / alpha + 0.5F : 0);
                        q[3] = static_cast<std::uint8_t>(alpha / 4 + 0.5F);
                    }
                levels.push_back(std::move(dst));
                sizes.emplace_back(nw, nh);
            }
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = static_cast<UINT>(w);
            desc.Height = static_cast<UINT>(h);
            desc.MipLevels = static_cast<UINT>(levels.size());
            desc.ArraySize = 1;
            desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_IMMUTABLE;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            std::vector<D3D11_SUBRESOURCE_DATA> data;
            for (std::size_t i = 0; i < levels.size(); ++i) data.push_back({levels[i].data(), static_cast<UINT>(sizes[i].first * 4), 0});
            ID3D11Texture2D* texture{};
            if (FAILED(device->CreateTexture2D(&desc, data.data(), &texture)) || !texture) return std::nullopt;
            ID3D11ShaderResourceView* view{};
            const auto hr = device->CreateShaderResourceView(texture, nullptr, &view);
            texture->Release();
            if (FAILED(hr) || !view) return std::nullopt;
            return Texture{view, inkW, inkH};
        }
    }

    void Load(ID3D11Device* device) {
        auto& store = Current();
        if (!device || store.device == device) return;
        ReleaseDeviceObjects();
        store.device = device;
        const auto root = AssetDir() / "pads";
        for (std::uint32_t button = 0; button < FUSIONUI_PAD_COUNT; ++button) {
            const auto name = std::string(core::padglyph::ArtName(button)) + ".png";
            if (auto texture = LoadMipmapped(device, root / "xbox" / name)) store.sets[0][button] = *texture;
            if (auto texture = LoadMipmapped(device, root / "playstation" / name)) store.sets[1][button] = *texture;
            // HUD colour starts from the pack's white face buttons; the rest are already white on grey.
            auto hudFile = root / "playstation" / "hud" / name;
            if (!std::filesystem::exists(hudFile)) hudFile = root / "playstation" / name;
            if (auto texture = LoadMipmapped(device, hudFile)) store.hudArt[button] = *texture;
            if (auto texture = LoadMipmapped(device, hudFile, true)) store.hudLight[button] = *texture;
        }
        if (auto texture = LoadMipmapped(device, root / "xbox" / "controller.png")) store.outlines[0] = *texture;
        if (auto texture = LoadMipmapped(device, root / "playstation" / "controller.png")) store.outlines[1] = *texture;
    }

    void ReleaseDeviceObjects() {
        auto& store = Current();
        for (auto* set : {&store.sets[0], &store.sets[1], &store.hudArt, &store.hudLight})
            for (auto& texture : *set) texture.Release();
        for (auto& texture : store.outlines) texture.Release();
        store.device = nullptr;
    }

    bool DrawControllerOutline(ImDrawList* list, ImVec2 min, ImVec2 max, ImU32 tint, bool playstation) {
        const auto& texture = Current().outlines[playstation ? 1 : 0];
        if (!texture) return false;
        namespace glyph = core::padglyph;
        const float padW = static_cast<float>(glyph::PaddedExtent(texture.width)), padH = static_cast<float>(glyph::PaddedExtent(texture.height));
        const ImVec2 uv0{glyph::PadOffset(texture.width) / padW, glyph::PadOffset(texture.height) / padH};
        const ImVec2 uv1{uv0.x + texture.width / padW, uv0.y + texture.height / padH};
        list->AddCallback(&BindMipSampler, nullptr);
        list->AddImage(texture.Id(), min, max, uv0, uv1, tint);
        list->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
        return true;
    }

    const Texture* Find(std::uint32_t button, bool playstation, bool hud) {
        if (button >= FUSIONUI_PAD_COUNT) return nullptr;
        const auto& texture = playstation && hud ? Current().hudArt[button] : Current().sets[playstation ? 1 : 0][button];
        return texture ? &texture : nullptr;
    }

    const Texture* HudLight(std::uint32_t button) {
        if (button >= FUSIONUI_PAD_COUNT) return nullptr;
        const auto& texture = Current().hudLight[button];
        return texture ? &texture : nullptr;
    }

    float FaceHeight(bool playstation) {
        const auto* face = Find(FUSIONUI_PAD_A, playstation);
        return face ? static_cast<float>(face->height) : 0.0F;
    }
}
