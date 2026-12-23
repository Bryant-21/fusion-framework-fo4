#include "fusionframework/Game.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/PluginCatalog.h"
#include "Clouds.h"
#include "../GameIDs.h"

#include <RE/N/NiCloningProcess.h>

#include <unordered_map>

// Clouds::Init takes the sky's cloud layers once, from Meshes\Sky\Clouds.nif: layer i is the i-th child with a
// BSSkyShaderProperty, and a weather's cloud texture i draws on it. A converted game's weathers number their layers
// by that game's own Clouds.nif, whose shapes differ, so on FO4's cut cloud cards they drew as hard-edged sheets.
// While a catalog plugin's weather is current, the layers are that plugin's mesh; any other weather gets FO4's back.
namespace fusionframework::clouds {
namespace {
using UpdateFn = void (*)(RE::Clouds*, RE::Sky*, float);
using SetBaseTexturesFn = void (*)(RE::Clouds*, const RE::TESWeather&);
using Layers = std::vector<RE::NiPointer<RE::BSGeometry>>;

// Clouds::bForceUpdate, after numLayers: Update then requests the current weather's textures again. OG and AE.
constexpr std::ptrdiff_t kForceUpdate = 0x512;

struct Catalog {
    const RE::TESFile* file;
    std::string mesh;
};
std::vector<Catalog> catalogs;  // load order
UpdateFn originalUpdate{};

const RE::Clouds* owner{};  // the Clouds whose FO4 layers fo4Layers holds; the sky makes a new one on reinitialising
Layers fo4Layers;
std::unordered_map<std::string, Layers> meshes;  // empty: the mesh failed to load
const std::string* shown{};                      // nullptr: FO4's layers

const std::string* MeshFor(const RE::TESWeather& weather)
{
    for (auto it = catalogs.rbegin(); it != catalogs.rend(); ++it)
        if (it->file->IsFormInMod(weather.GetFormID())) return &it->mesh;
    return nullptr;
}

RE::BSSkyShaderProperty* SkyShader(RE::BSGeometry& geometry)
{
    return netimmerse_cast<RE::BSSkyShaderProperty*>(geometry.properties[1].get());
}

// Clouds::Init's own load arguments. A clone, so the cached model keeps its children.
Layers Load(const std::string& mesh)
{
    RE::BSModelDB::DBTraits::ArgsType args{};
    reinterpret_cast<std::uint8_t*>(&args)[8] = 0xD0;
    reinterpret_cast<std::uint8_t*>(&args)[9] = 0x02;
    RE::NiPointer<RE::NiNode> model;
    const auto path = "Meshes\\" + mesh;
    if (RE::BSModelDB::Demand(path.c_str(), &model, args) != RE::BSResource::ErrorCode::kNone || !model) {
        spdlog::error("clouds: {} did not load; Fallout 4's clouds stay", path);
        return {};
    }
    RE::NiCloningProcess cloning{};
    cloning.copyType = RE::NiCloningProcess::CopyType::kCopyExact;
    cloning.scale = {1, 1, 1};
    RE::NiPointer<RE::NiObject> clone{model->CreateClone(cloning)};
    model->ProcessClone(cloning);
    auto* root = clone ? clone->IsNode() : nullptr;
    Layers layers;
    if (root) {
        for (auto& child : root->children) {
            auto* geometry = child ? child->IsGeometry() : nullptr;
            if (geometry && SkyShader(*geometry) && layers.size() < RE::Clouds::kMaxLayers) layers.emplace_back(geometry);
        }
    }
    if (layers.empty()) spdlog::error("clouds: {} has no cloud layers; Fallout 4's clouds stay", path);
    else spdlog::info("clouds: {} loaded, {} layer(s)", path, layers.size());
    return layers;
}

void Show(RE::Clouds& clouds, const Layers& layers)
{
    auto* root = clouds.root.get();
    for (std::uint16_t i = 0; i < clouds.numLayers; ++i)
        if (clouds.clouds[i]) root->DetachChild(clouds.clouds[i].get());
    for (std::size_t i = 0; i < RE::Clouds::kMaxLayers; ++i) clouds.clouds[i] = i < layers.size() ? layers[i] : nullptr;
    for (std::size_t i = 0; i < layers.size(); ++i) {
        // CommonLib's starsIndex is the property's cloud layer: the sky shader scrolls and colours it by that index.
        // Loading numbers it from a counter Clouds::Init resets, so a second mesh's layers would start past FO4's.
        if (auto* shader = SkyShader(*layers[i])) shader->starsIndex = static_cast<std::uint16_t>(i);
        root->AttachChild(layers[i].get(), true);
    }
    clouds.numLayers = static_cast<std::uint16_t>(layers.size());
}

void Update(RE::Clouds* clouds, RE::Sky* sky, float seconds)
{
    if (clouds && sky && sky->currentWeather && clouds->numLayers) {
        if (clouds != owner) {
            owner = clouds;
            fo4Layers.assign(clouds->clouds, clouds->clouds + clouds->numLayers);
            shown = nullptr;
        }
        const auto* wanted = MeshFor(*sky->currentWeather);
        if (wanted != shown) {
            const Layers* layers = &fo4Layers;
            if (wanted) {
                auto found = meshes.find(*wanted);
                if (found == meshes.end()) found = meshes.emplace(*wanted, Load(*wanted)).first;
                if (!found->second.empty()) layers = &found->second;
            }
            shown = wanted;
            Show(*clouds, *layers);
            // During a transition the base textures are the outgoing weather's; Update fades in the current one's.
            static REL::Relocation<SetBaseTexturesFn> setBaseTextures{ids::Clouds::SetBaseTexturesFromWeather};
            setBaseTextures(clouds, sky->lastWeather ? *sky->lastWeather : *sky->currentWeather);
            *reinterpret_cast<bool*>(reinterpret_cast<std::uintptr_t>(clouds) + kForceUpdate) = true;
            spdlog::info("clouds: weather [{:08X}] shows {}", sky->currentWeather->GetFormID(),
                         layers == &fo4Layers ? std::string("Fallout 4's clouds") : *wanted);
        }
    }
    originalUpdate(clouds, sky, seconds);
}
}

void Install()
{
    if (originalUpdate) return;
    for (const auto& document : catalog::LoadDocuments("FusionFramework", "Clouds")) {
        const auto mesh = document.json.is_object() ? document.json.find("mesh") : document.json.end();
        const auto* file = forms::LoadedFile(document.plugin);
        if (!file || mesh == document.json.end() || !mesh->is_string() || mesh->get<std::string>().empty()) {
            spdlog::error("clouds: {}: {}", document.plugin, file ? "needs a \"mesh\" path" : "plugin is not loaded");
            continue;
        }
        catalogs.push_back({file, mesh->get<std::string>()});
        spdlog::info("clouds: {}'s weathers draw on Meshes\\{}", document.plugin, catalogs.back().mesh);
    }
    if (catalogs.empty()) return;
    REL::Relocation<std::uintptr_t> table{RE::VTABLE::Clouds[0]};
    originalUpdate = reinterpret_cast<UpdateFn>(table.write_vfunc(2, &Update));
    spdlog::info("clouds: Clouds::Update (vtable 2) hooked");
}
}
