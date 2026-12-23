#include "fusionframework/Game.h"
#include "fusionframework/Hooks.h"
#include "Weather.h"
#include "../FrameworkToml.h"
#include "../GameIDs.h"

#include <DirectXMath.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <atomic>
#include <map>
#include <mutex>
#include <optional>
#include <random>
#include <thread>

namespace fusionframework::weather {
namespace {
using Microsoft::WRL::ComPtr;
using namespace DirectX;

constexpr UINT kNoise = 64;
constexpr std::size_t kAirLayers = 4;
constexpr double kNoiseTile = 5200;   // units before the gusts repeat, as in the shader
constexpr float kFarBox = 2.2F;       // the second box of bits, against the first
constexpr float kFlash = 1.4F;        // light at the heart of a flash, against the sky's
constexpr float kBolt = 14;           // and of a bolt to the ground
constexpr UINT kPieces = 96, kStrands = 11;  // of a bolt, as in the shader
constexpr float kMaskWidth = 4400;    // the rain mask reaches as far as the second box

struct FrameConstants {
    XMFLOAT4X4 viewProj, invViewProj;
    float mask[4][4];
    float eye[4], screen[4], forward[4], sun[4], sunColor[4], ambient[4], march[4], cameraMotion[4], up[4], place[4], skylight[4], fogRange[4], fogHeights[4], fogCurve[4], right[4], above[4];
};
struct FallConstants {
    float color[4], shape[4], cell[4], travel[4][4], velocity[4][4];
};
struct AirLayer {
    float color[4], scroll[4];
};
struct StormShape {
    float place[4], heights[4], color[4], parts[4], flash[4], scroll[4], cloud[4];
};
struct FunnelShape {
    float place[4], shape[4], color[4], sway[4];
};
struct VolumeConstants {
    AirLayer air[kAirLayers];
    StormShape storms[kMaxStorms];
    FunnelShape funnels[kMaxFunnels];
};
struct BoltConstants {
    float foot[4], light[4], shape[4];
};

struct Shaders {
    ComPtr<ID3DBlob> fallVertex, fallPixel, screenVertex, settlePixel, airPixel, smoothPixel, composePixel, boltVertex, boltPixel, flashPixel;
    std::vector<std::uint8_t> noise;
};

// What one layer's bits have been through: the way they have gone and their wind, eased so a change does not make them jump.
struct Drift {
    std::string owner;
    Kind kind{};
    double travel[4][3]{};
    float wind[2]{};
    bool fresh = true;
};

struct Gpu {
    ComPtr<ID3D11Buffer> frame, fall, volumes, bolt;
    ComPtr<ID3D11VertexShader> fallVertex, screenVertex, boltVertex;
    ComPtr<ID3D11PixelShader> fallPixel, settlePixel, airPixel, smoothPixel, composePixel, boltPixel, flashPixel;
    ComPtr<ID3D11BlendState> over, compose, settle;
    ComPtr<ID3D11RasterizerState> rasterizer;
    ComPtr<ID3D11DepthStencilState> depthOff;
    ComPtr<ID3D11SamplerState> wrap, clamp;
    ComPtr<ID3D11ShaderResourceView> noise;
    ComPtr<ID3D11Texture2D> mask;
    ComPtr<ID3D11ShaderResourceView> maskView;
    // The air at a quarter of the size each way, marched and then smoothed.
    ComPtr<ID3D11RenderTargetView> light[2], depth[2];
    ComPtr<ID3D11ShaderResourceView> lightView[2], depthView[2];
    UINT width = 0, height = 0;
} gpu;

std::mutex mutex;  // down to `falling`; everything else belongs to the thread that draws
std::vector<Layer> layers;
struct Sky {
    std::uint32_t world;
    std::vector<Storm> storms;
};
std::map<std::string, Sky, std::less<>> skies;
struct Struck {
    std::uint32_t world;
    Bolt bolt;
    float age = 0;
};
std::vector<Struck> bolts;
Settings settings;
bool logCost = false;
RE::NiPoint3 falling{0, 0, -1};  // the way the thickest layer comes down

std::atomic<bool> shadersReady = false, failed = false;
Shaders shaders;
std::vector<Drift> drifts;
bool maskDrawn = false;
float maskMatrix[4][4]{};
double seconds = 0;
float lying = 0;  // snow on the ground, 0 to 1
std::atomic<bool> lieNow = false;
std::optional<RE::NiPoint3> lastCamera;

void Fail(std::string_view reason)
{
    failed = true;
    spdlog::error("weather: {}; no weather effects", reason);
}

ComPtr<ID3DBlob> Compile(const std::string& source, const char* entry, const char* target)
{
    ComPtr<ID3DBlob> code, errors;
    if (FAILED(::D3DCompile(source.data(), source.size(), "Weather", nullptr, nullptr, entry, target,
                            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors)))
        throw std::runtime_error(std::string(entry) + ": " + (errors ? static_cast<const char*>(errors->GetBufferPointer()) : "compile failed"));
    return code;
}

// Two channels of value noise that repeat in every direction: broad shapes, and the wisps on them.
std::vector<std::uint8_t> MakeNoise()
{
    std::mt19937 random(21);
    const auto octave = [&](int cells) {
        std::vector<float> lattice(cells * cells * cells);
        for (auto& value : lattice) value = static_cast<float>(random()) / static_cast<float>(random.max());
        return [=, lattice = std::move(lattice)](UINT x, UINT y, UINT z) {
            const auto split = [&](UINT at, int& low, float& part) {
                const float scaled = static_cast<float>(at) * static_cast<float>(cells) / kNoise;
                low = static_cast<int>(scaled);
                part = scaled - static_cast<float>(low);
                part = part * part * (3 - 2 * part);
            };
            int i, j, k;
            float u, v, w;
            split(x, i, u), split(y, j, v), split(z, k, w);
            const auto at = [&](int a, int b, int c) { return lattice[((k + c) % cells * cells + (j + b) % cells) * cells + (i + a) % cells]; };
            const auto plane = [&](int c) { return std::lerp(std::lerp(at(0, 0, c), at(1, 0, c), u), std::lerp(at(0, 1, c), at(1, 1, c), u), v); };
            return std::lerp(plane(0), plane(1), w);
        };
    };
    const auto a = octave(4), b = octave(8), c = octave(16), d = octave(32);
    std::vector<std::uint8_t> texels(kNoise * kNoise * kNoise * 2);
    std::size_t out = 0;
    for (UINT z = 0; z < kNoise; ++z)
        for (UINT y = 0; y < kNoise; ++y)
            for (UINT x = 0; x < kNoise; ++x) {
                const float mid = b(x, y, z), fine = c(x, y, z), finest = d(x, y, z);
                // Value noise crowds the middle; the stretch gives it real gaps and real cores.
                const auto store = [&](float value) { texels[out++] = static_cast<std::uint8_t>(std::clamp((value - 0.5F) * 1.9F + 0.5F, 0.0F, 1.0F) * 255); };
                store(0.55F * a(x, y, z) + 0.28F * mid + 0.12F * fine + 0.05F * finest);
                store(0.45F * mid + 0.35F * fine + 0.20F * finest);
            }
    return texels;
}

void Prepare()
{
    static constexpr unsigned char text[]{
#include "Weather.hlsl.h"
    };
    const std::string source(reinterpret_cast<const char*>(text), sizeof(text) - 1);  // bin2c ends the file with a NUL
    shaders = {Compile(source, "FallVS", "vs_5_0"), Compile(source, "FallPS", "ps_5_0"), Compile(source, "ScreenVS", "vs_5_0"),
               Compile(source, "SettlePS", "ps_5_0"),
               Compile(source, "AirPS", "ps_5_0"), Compile(source, "SmoothPS", "ps_5_0"), Compile(source, "ComposePS", "ps_5_0"),
               Compile(source, "BoltVS", "vs_5_0"), Compile(source, "BoltPS", "ps_5_0"), Compile(source, "FlashPS", "ps_5_0"), MakeNoise()};
}

bool CreateGpu(ID3D11Device* device)
{
    if (gpu.composePixel) return true;
    const auto buffer = [&](ComPtr<ID3D11Buffer>& out, UINT size) {
        const D3D11_BUFFER_DESC desc{.ByteWidth = size, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
        return SUCCEEDED(device->CreateBuffer(&desc, nullptr, &out));
    };
    // Colour only: the scene's alpha stays.
    const auto blend = [&](ComPtr<ID3D11BlendState>& out, D3D11_BLEND own, D3D11_BLEND scene) {
        D3D11_BLEND_DESC desc{};
        desc.RenderTarget[0] = {TRUE, own, scene, D3D11_BLEND_OP_ADD, D3D11_BLEND_ZERO, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD,
            D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE};
        return SUCCEEDED(device->CreateBlendState(&desc, &out));
    };
    const auto sampler = [&](ComPtr<ID3D11SamplerState>& out, D3D11_FILTER filter, D3D11_TEXTURE_ADDRESS_MODE mode) {
        const D3D11_SAMPLER_DESC desc{.Filter = filter, .AddressU = mode, .AddressV = mode, .AddressW = mode, .MaxLOD = D3D11_FLOAT32_MAX};
        return SUCCEEDED(device->CreateSamplerState(&desc, &out));
    };
    const auto vertex = [&](ComPtr<ID3D11VertexShader>& out, const ComPtr<ID3DBlob>& code) {
        return SUCCEEDED(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &out));
    };
    const auto pixel = [&](ComPtr<ID3D11PixelShader>& out, const ComPtr<ID3DBlob>& code) {
        return SUCCEEDED(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &out));
    };
    const D3D11_RASTERIZER_DESC raster{.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE};
    const D3D11_DEPTH_STENCIL_DESC depth{.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, .DepthFunc = D3D11_COMPARISON_ALWAYS};
    const D3D11_TEXTURE3D_DESC volume{kNoise, kNoise, kNoise, 1, DXGI_FORMAT_R8G8_UNORM, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA texels{shaders.noise.data(), kNoise * 2, kNoise * kNoise * 2};
    ComPtr<ID3D11Texture3D> noise;
    if (!buffer(gpu.frame, sizeof(FrameConstants)) || !buffer(gpu.fall, sizeof(FallConstants)) || !buffer(gpu.volumes, sizeof(VolumeConstants)) ||
        !buffer(gpu.bolt, sizeof(BoltConstants)) || !vertex(gpu.boltVertex, shaders.boltVertex) || !pixel(gpu.boltPixel, shaders.boltPixel) ||
        !pixel(gpu.flashPixel, shaders.flashPixel) ||
        !blend(gpu.over, D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA) || !blend(gpu.compose, D3D11_BLEND_ONE, D3D11_BLEND_SRC_ALPHA) ||
        !blend(gpu.settle, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA) ||
        !sampler(gpu.wrap, D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_TEXTURE_ADDRESS_WRAP) ||
        !sampler(gpu.clamp, D3D11_FILTER_MIN_MAG_MIP_POINT, D3D11_TEXTURE_ADDRESS_CLAMP) ||
        FAILED(device->CreateRasterizerState(&raster, &gpu.rasterizer)) || FAILED(device->CreateDepthStencilState(&depth, &gpu.depthOff)) ||
        FAILED(device->CreateTexture3D(&volume, &texels, &noise)) || FAILED(device->CreateShaderResourceView(noise.Get(), nullptr, &gpu.noise)) ||
        !vertex(gpu.fallVertex, shaders.fallVertex) || !vertex(gpu.screenVertex, shaders.screenVertex) || !pixel(gpu.fallPixel, shaders.fallPixel) ||
        !pixel(gpu.settlePixel, shaders.settlePixel) || !pixel(gpu.airPixel, shaders.airPixel) || !pixel(gpu.smoothPixel, shaders.smoothPixel) || !pixel(gpu.composePixel, shaders.composePixel)) {
        gpu = {};
        return false;
    }
    return true;
}

bool SizeAir(ID3D11Device* device, UINT width, UINT height)
{
    if (gpu.width == width && gpu.height == height) return true;
    gpu.width = gpu.height = 0;
    for (int i = 0; i < 2; ++i) {
        const auto target = [&](DXGI_FORMAT format, ComPtr<ID3D11RenderTargetView>& write, ComPtr<ID3D11ShaderResourceView>& read) {
            const D3D11_TEXTURE2D_DESC desc{width, height, 1, 1, format, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE};
            ComPtr<ID3D11Texture2D> texture;
            return SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &texture)) &&
                   SUCCEEDED(device->CreateRenderTargetView(texture.Get(), nullptr, write.ReleaseAndGetAddressOf())) &&
                   SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, read.ReleaseAndGetAddressOf()));
        };
        if (!target(DXGI_FORMAT_R16G16B16A16_FLOAT, gpu.light[i], gpu.lightView[i]) || !target(DXGI_FORMAT_R32_FLOAT, gpu.depth[i], gpu.depthView[i])) return false;
    }
    gpu.width = width, gpu.height = height;
    return true;
}

// The state the passes change, put back exactly.
class SavedState {
public:
    explicit SavedState(ID3D11DeviceContext* context) : context_(context)
    {
        context->IAGetInputLayout(&layout_);
        context->IAGetPrimitiveTopology(&topology_);
        context->VSGetShader(&vertex_, nullptr, nullptr);
        context->HSGetShader(&hull_, nullptr, nullptr);
        context->DSGetShader(&domain_, nullptr, nullptr);
        context->GSGetShader(&geometry_, nullptr, nullptr);
        context->PSGetShader(&pixel_, nullptr, nullptr);
        context->VSGetConstantBuffers(0, kBuffers, vertexBuffers_);
        context->PSGetConstantBuffers(0, kBuffers, pixelBuffers_);
        context->VSGetShaderResources(0, kViews, vertexViews_);
        context->PSGetShaderResources(0, kViews, pixelViews_);
        context->VSGetSamplers(0, kSamplers, vertexSamplers_);
        context->PSGetSamplers(0, kSamplers, pixelSamplers_);
        context->RSGetState(&rasterizer_);
        context->RSGetViewports(&viewportCount_, viewports_);
        context->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, targets_, &depth_);
        context->OMGetBlendState(&blend_, blendFactor_, &sampleMask_);
        context->OMGetDepthStencilState(&depthState_, &stencilRef_);
    }
    SavedState(const SavedState&) = delete;
    SavedState& operator=(const SavedState&) = delete;
    ~SavedState()
    {
        context_->IASetInputLayout(layout_.Get());
        context_->IASetPrimitiveTopology(topology_);
        context_->VSSetShader(vertex_.Get(), nullptr, 0);
        context_->HSSetShader(hull_.Get(), nullptr, 0);
        context_->DSSetShader(domain_.Get(), nullptr, 0);
        context_->GSSetShader(geometry_.Get(), nullptr, 0);
        context_->PSSetShader(pixel_.Get(), nullptr, 0);
        context_->VSSetConstantBuffers(0, kBuffers, vertexBuffers_);
        context_->PSSetConstantBuffers(0, kBuffers, pixelBuffers_);
        // Read views off first: the depth cannot come back as an output while a shader still reads it.
        ID3D11ShaderResourceView* none[kViews]{};
        context_->VSSetShaderResources(0, kViews, none);
        context_->PSSetShaderResources(0, kViews, none);
        context_->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, targets_, depth_.Get());
        context_->VSSetShaderResources(0, kViews, vertexViews_);
        context_->PSSetShaderResources(0, kViews, pixelViews_);
        context_->VSSetSamplers(0, kSamplers, vertexSamplers_);
        context_->PSSetSamplers(0, kSamplers, pixelSamplers_);
        context_->RSSetState(rasterizer_.Get());
        context_->RSSetViewports(viewportCount_, viewports_);
        context_->OMSetBlendState(blend_.Get(), blendFactor_, sampleMask_);
        context_->OMSetDepthStencilState(depthState_.Get(), stencilRef_);
        const auto release = [](auto& list) {
            for (auto* item : list)
                if (item) item->Release();
        };
        release(vertexBuffers_), release(pixelBuffers_), release(vertexViews_), release(pixelViews_), release(vertexSamplers_), release(pixelSamplers_), release(targets_);
    }
    ID3D11RenderTargetView* Target() const { return targets_[0]; }

private:
    static constexpr UINT kBuffers = 3, kViews = 6, kSamplers = 2;
    ID3D11DeviceContext* context_;
    ComPtr<ID3D11InputLayout> layout_;
    D3D11_PRIMITIVE_TOPOLOGY topology_{};
    ComPtr<ID3D11VertexShader> vertex_;
    ComPtr<ID3D11HullShader> hull_;
    ComPtr<ID3D11DomainShader> domain_;
    ComPtr<ID3D11GeometryShader> geometry_;
    ComPtr<ID3D11PixelShader> pixel_;
    ID3D11Buffer *vertexBuffers_[kBuffers]{}, *pixelBuffers_[kBuffers]{};
    ID3D11ShaderResourceView *vertexViews_[kViews]{}, *pixelViews_[kViews]{};
    ID3D11SamplerState *vertexSamplers_[kSamplers]{}, *pixelSamplers_[kSamplers]{};
    ComPtr<ID3D11RasterizerState> rasterizer_;
    UINT viewportCount_ = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    D3D11_VIEWPORT viewports_[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
    ID3D11RenderTargetView* targets_[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
    ComPtr<ID3D11DepthStencilView> depth_;
    ComPtr<ID3D11BlendState> blend_;
    FLOAT blendFactor_[4]{};
    UINT sampleMask_ = 0;
    ComPtr<ID3D11DepthStencilState> depthState_;
    UINT stencilRef_ = 0;
};

// GPU milliseconds of the whole draw, to the log every few seconds with [Weather] devLogCost.
class Cost {
public:
    explicit Cost(const char* what) : what_(what) {}
    void Begin(ID3D11Device* device, ID3D11DeviceContext* context)
    {
        auto& set = sets_[next_];
        if (!set.span) {
            const D3D11_QUERY_DESC span{D3D11_QUERY_TIMESTAMP_DISJOINT}, stamp{D3D11_QUERY_TIMESTAMP};
            device->CreateQuery(&span, &set.span), device->CreateQuery(&stamp, &set.begin), device->CreateQuery(&stamp, &set.end);
        } else {
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT span{};
            UINT64 begin{}, end{};
            if (context->GetData(set.span.Get(), &span, sizeof(span), 0) == S_OK && context->GetData(set.begin.Get(), &begin, sizeof(begin), 0) == S_OK &&
                context->GetData(set.end.Get(), &end, sizeof(end), 0) == S_OK && !span.Disjoint) {
                total_ += static_cast<double>(end - begin) * 1000 / static_cast<double>(span.Frequency);
                if (++count_ == 300) {
                    spdlog::info("weather: {} costs {:.3f} ms GPU a frame at {} x {}", what_, total_ / count_, gpu.width * 4, gpu.height * 4);
                    total_ = count_ = 0;
                }
            }
        }
        context->Begin(set.span.Get());
        context->End(set.begin.Get());
    }
    void End(ID3D11DeviceContext* context)
    {
        auto& set = sets_[next_];
        context->End(set.end.Get());
        context->End(set.span.Get());
        next_ = (next_ + 1) % sets_.size();
    }

private:
    struct Set {
        ComPtr<ID3D11Query> span, begin, end;
    };
    const char* what_;
    std::array<Set, 6> sets_;
    std::size_t next_ = 0;
    double total_ = 0;
    int count_ = 0;
} cost{"the air"}, settleCost{"lying snow"};

bool Outdoors()
{
    const auto* tes = RE::TES::GetSingleton();
    const auto* player = RE::PlayerCharacter::GetSingleton();
    const auto* cell = player ? player->GetParentCell() : nullptr;
    return tes && tes->worldSpace && cell && !cell->IsInterior();
}

Drift& DriftOf(const Layer& layer)
{
    for (auto& drift : drifts)
        if (drift.kind == layer.fall.kind && drift.owner == layer.owner) return drift;
    return drifts.emplace_back(layer.owner, layer.fall.kind);
}

// How fast each quarter of the bits goes, against the layer's own speed.
constexpr float kPaces[4]{0.78F, 0.93F, 1.08F, 1.27F};

void Blow(const std::vector<Layer>& current, const RE::Sky& sky, float dt)
{
    std::erase_if(drifts, [&](const Drift& drift) {
        return std::ranges::none_of(current, [&](const Layer& layer) { return layer.fall.kind == drift.kind && layer.owner == drift.owner; });
    });
    for (const auto& layer : current) {
        auto& drift = DriftOf(layer);
        const auto wind = WindOf(layer.fall, sky.windSpeed, sky.windAngle);
        const float ease = std::exchange(drift.fresh, false) ? 1 : 1 - std::exp(-dt / 2);
        drift.wind[0] += (wind.x - drift.wind[0]) * ease;
        drift.wind[1] += (wind.y - drift.wind[1]) * ease;
        const auto& look = LookOf(layer.fall.kind);
        for (int i = 0; i < 4; ++i) {
            drift.travel[i][0] += drift.wind[0] * look.windShare * kPaces[i] * dt;
            drift.travel[i][1] += drift.wind[1] * look.windShare * kPaces[i] * dt;
            drift.travel[i][2] -= look.fall * kPaces[i] * dt;
        }
    }
    if (current.empty()) return;
    // Never flatter than 35 degrees off plumb: the rain mask looks along it.
    const auto thickest = std::ranges::max_element(current, {}, &Layer::shown);
    const auto& drift = DriftOf(*thickest);
    const auto& look = LookOf(thickest->fall.kind);
    const float x = drift.wind[0] * look.windShare, y = drift.wind[1] * look.windShare;
    const float down = std::max(look.fall, 1.43F * std::hypot(x, y)), length = std::hypot(x, y, down);
    const std::scoped_lock lock(mutex);
    falling = {x / length, y / length, -down / length};
}

RE::NiPoint3 FallDirection()
{
    const std::scoped_lock lock(mutex);
    return falling;
}

bool WantsMask()
{
    if (failed || !shadersReady || !Outdoors()) return false;
    const std::scoped_lock lock(mutex);
    return settings.enabled && (lying > 0 || std::ranges::any_of(layers, [](const Layer& layer) { return layer.shown > 0; }));
}

bool KeepMask()
{
    auto* data = RE::BSGraphics::GetRendererData();
    auto* manager = RE::BSGraphics::RenderTargetManager::GetSingleton();
    const auto id = manager->GetDepthStencilTargetPlatformID(std::to_underlying(RE::BSGraphics::DepthStencilTargetID::kRainOcclusion));
    if (!data || id >= std::size(data->depthStencilTargets)) return false;
    auto* source = reinterpret_cast<ID3D11Texture2D*>(data->depthStencilTargets[id].texture);
    auto* view = reinterpret_cast<ID3D11ShaderResourceView*>(data->depthStencilTargets[id].srViewDepth);
    auto* context = reinterpret_cast<ID3D11DeviceContext*>(data->context);
    if (!source || !view || !context) return false;
    D3D11_TEXTURE2D_DESC desc{}, own{};
    source->GetDesc(&desc);
    if (gpu.mask) gpu.mask->GetDesc(&own);
    if (own.Width != desc.Width || own.Height != desc.Height) {
        ComPtr<ID3D11Device> device;
        context->GetDevice(&device);
        D3D11_SHADER_RESOURCE_VIEW_DESC viewDesc{};
        view->GetDesc(&viewDesc);
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(device->CreateTexture2D(&desc, nullptr, gpu.mask.ReleaseAndGetAddressOf())) ||
            FAILED(device->CreateShaderResourceView(gpu.mask.Get(), &viewDesc, gpu.maskView.ReleaseAndGetAddressOf()))) {
            gpu.mask = nullptr;
            return false;
        }
        spdlog::info("weather: roofs come from the game's {} x {} rain mask", desc.Width, desc.Height);
    }
    // The game reuses its target before the scene is finished.
    context->CopyResource(gpu.mask.Get(), source);
    std::memcpy(maskMatrix, RE::Precipitation::GetOcclusionMatrix(), sizeof(maskMatrix));
    return true;
}

using RenderMaskFn = void (*)();
RenderMaskFn originalRenderMask{};

// The game draws its rain mask only while its own rain falls; it is drawn here for everything else that does.
void RenderMask()
{
    auto* sky = RE::Sky::GetSingleton();
    maskDrawn = false;
    if (!sky || !sky->precip || !WantsMask()) return originalRenderMask();
    auto& matrix = RE::Precipitation::GetOcclusionMatrix();
    matrix[0][0] = matrix[0][1] = matrix[0][2] = 0;
    originalRenderMask();
    if (matrix[0][0] == 0 && matrix[0][1] == 0 && matrix[0][2] == 0) {
        auto& width = RE::Precipitation::GetBoxSize();
        auto& direction = RE::Precipitation::GetDirection();
        const auto usualWidth = std::exchange(width, kMaskWidth);
        const auto usualDirection = std::exchange(direction, FallDirection());
        sky->precip->RenderOcclusionMapImpl(nullptr);
        width = usualWidth;
        direction = usualDirection;
    }
    maskDrawn = KeepMask();
}

using DoQueryFn = void (*)(void*, void*, void*, void*, bool, const RE::NiPoint3*, float, void*, void*, bool, const RE::NiPoint3*, float, void*, void*);
DoQueryFn originalDoQuery{};

// With precomputed visibility the mask draws only what this query finds along the rain, and the game skips that when it is dry.
void DoQuery(void* self, void* camera, void* ids, void* objects, bool shadows, const RE::NiPoint3* light, float shadowFar, void* shadowIds,
             void* shadowObjects, bool rain, const RE::NiPoint3* direction, float distance, void* rainIds, void* rainObjects)
{
    RE::NiPoint3 own;
    if (!rain && WantsMask()) {
        rain = true;
        own = FallDirection();
        direction = &own;
        distance = kMaskWidth / 2;
    }
    originalDoQuery(self, camera, ids, objects, shadows, light, shadowFar, shadowIds, shadowObjects, rain, direction, distance, rainIds, rainObjects);
}

// Eased, so a cliff's edge does not switch the haze on and off.
float HeightOverLand(const RE::NiPoint3& eye, float dt)
{
    static REL::Relocation<bool (*)(RE::TESObjectLAND*, const RE::NiPoint3&, float&)> sample{ids::Weather::GetLandHeight};
    static float land = 0;
    const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
    float now = 0;
    if (cell->cellLand && cell->cellLand->loadedData && sample(cell->cellLand, eye, now))
        land += (now - land) * (std::abs(now - land) > 4096 ? 1 : 1 - std::exp(-dt * 2));
    return std::max(eye.z - land, 0.0F);
}

// What every pass is drawn with.
void Begin(ID3D11DeviceContext* context, const FrameConstants& frame)
{
    context->UpdateSubresource(gpu.frame.Get(), 0, nullptr, &frame, 0, 0);
    ID3D11Buffer* buffers[]{gpu.frame.Get(), gpu.fall.Get(), gpu.volumes.Get()};
    ID3D11SamplerState* samplers[]{gpu.wrap.Get(), gpu.clamp.Get()};
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->HSSetShader(nullptr, nullptr, 0);
    context->DSSetShader(nullptr, nullptr, 0);
    context->GSSetShader(nullptr, nullptr, 0);
    context->VSSetConstantBuffers(0, 3, buffers);
    context->PSSetConstantBuffers(0, 3, buffers);
    context->VSSetSamplers(0, 2, samplers);
    context->PSSetSamplers(0, 2, samplers);
    context->RSSetState(gpu.rasterizer.Get());
    context->OMSetDepthStencilState(gpu.depthOff.Get(), 0);
}

void Put(float (&out)[4], float x, float y, float z, float w = 0)
{
    out[0] = x, out[1] = y, out[2] = z, out[3] = w;
}

const RE::BSGraphics::CameraStateData& WorldCamera(RE::BSGraphics::State& state)
{
    // Both jitter variants of the world camera sit in the cache; the one matching TAA is this frame's.
    static const REL::Relocation<RE::NiCamera**> camera{ids::LightLOD::WorldCamera};
    static const REL::Relocation<bool*> taa{ids::LightLOD::EnableTAA};
    const RE::BSGraphics::CameraStateData* found = nullptr;
    for (const auto& entry : state.cameraDataCache)
        if (entry.referenceCamera == *camera && (!found || entry.useJitter == *taa)) found = &entry;
    return found ? *found : state.cameraState;
}

// The part of a target the scene fills.
std::pair<float, float> Drawn(const D3D11_TEXTURE2D_DESC& desc)
{
    const auto* manager = RE::BSGraphics::RenderTargetManager::GetSingleton();
    auto width = static_cast<float>(desc.Width), height = static_cast<float>(desc.Height);
    if (manager->IsDynamicResolutionCurrentlyActivated()) {
        width = std::round(width * std::clamp(manager->GetDynamicWidthRatio(), 0.1F, 1.0F));
        height = std::round(height * std::clamp(manager->GetDynamicHeightRatio(), 0.1F, 1.0F));
    }
    return {width, height};
}

// What every pass needs to know of the camera.
bool See(FrameConstants& frame, RE::NiPoint3& eye, float width, float height)
{
    const auto& camera = WorldCamera(*RE::BSGraphics::State::GetSingleton());
    const auto& matrices = camera.camViewData;
    const XMMATRIX viewProj(matrices.viewProjMat[0], matrices.viewProjMat[1], matrices.viewProjMat[2], matrices.viewProjMat[3]);
    XMVECTOR determinant, viewDeterminant;
    const auto inverse = XMMatrixInverse(&determinant, viewProj);
    const auto view = XMMatrixInverse(&viewDeterminant, XMMATRIX(matrices.viewMat[0], matrices.viewMat[1], matrices.viewMat[2], matrices.viewMat[3]));
    if (std::abs(XMVectorGetX(determinant)) <= 1e-6F || XMVector3IsNaN(view.r[3]) || XMVector3IsInfinite(view.r[3])) return false;

    XMStoreFloat4x4(&frame.viewProj, viewProj);
    XMStoreFloat4x4(&frame.invViewProj, inverse);
    std::memcpy(frame.mask, maskMatrix, sizeof(maskMatrix));
    XMStoreFloat3(reinterpret_cast<XMFLOAT3*>(frame.eye), view.r[3]);
    // Clip y is column 1, whose length is the projection's vertical scale whatever way the view is turned.
    frame.eye[3] = height / 2 * XMVectorGetX(XMVector3Length(XMMatrixTranspose(viewProj).r[1]));
    Put(frame.screen, width, height, 1 / width, 1 / height);
    XMStoreFloat3(reinterpret_cast<XMFLOAT3*>(frame.forward), XMVector3Normalize(view.r[2]));
    frame.forward[3] = maskDrawn ? 1.0F : 0.0F;
    Put(frame.up, XMVectorGetZ(view.r[0]), XMVectorGetZ(view.r[1]), XMVectorGetZ(view.r[2]), lying);
    XMStoreFloat3(reinterpret_cast<XMFLOAT3*>(frame.right), view.r[0]);
    XMStoreFloat3(reinterpret_cast<XMFLOAT3*>(frame.above), view.r[1]);
    eye = {frame.eye[0] + camera.posAdjust.x, frame.eye[1] + camera.posAdjust.y, frame.eye[2] + camera.posAdjust.z};
    const auto wrap = [](float at) { return static_cast<float>(std::fmod(at, kNoiseTile)); };
    Put(frame.place, wrap(eye.x), wrap(eye.y), wrap(eye.z));
    return true;
}

// Snow builds up over a minute and a half of heavy fall and melts a little slower.
void Lie(const std::vector<Layer>& current, float dt)
{
    float target = 0;
    for (const auto& layer : current)
        if (LookOf(layer.fall.kind).settles) target = std::max(target, layer.shown);
    lying = lieNow.exchange(false) ? target : lying + std::clamp(target - lying, -dt / 130, dt / 90);
}

// Runs over the finished G-buffer, before any light reads it.
void Settle()
{
    auto* data = RE::BSGraphics::GetRendererData();
    auto* manager = RE::BSGraphics::RenderTargetManager::GetSingleton();
    auto* context = data ? reinterpret_cast<ID3D11DeviceContext*>(data->context) : nullptr;
    if (lying <= 0 || !gpu.composePixel || !context || !manager || !Outdoors()) return;
    {
        const std::scoped_lock lock(mutex);
        if (!settings.enabled) return;
    }
    const auto& albedo = manager->GetRenderTarget(std::to_underlying(RE::BSGraphics::RenderTargetID::kGBufferAlbedoSpecular));
    auto* target = reinterpret_cast<ID3D11RenderTargetView*>(albedo.rtView);
    auto* normal = reinterpret_cast<ID3D11ShaderResourceView*>(
        manager->GetRenderTarget(std::to_underlying(RE::BSGraphics::RenderTargetID::kGBufferNormal)).srView);
    auto* depth = reinterpret_cast<ID3D11ShaderResourceView*>(
        manager->GetDepthStencilTarget(std::to_underlying(RE::BSGraphics::DepthStencilTargetID::kMain)).srViewDepth);
    if (!albedo.texture || !target || !normal || !depth) return;
    D3D11_TEXTURE2D_DESC desc{};
    reinterpret_cast<ID3D11Texture2D*>(albedo.texture)->GetDesc(&desc);
    const auto [width, height] = Drawn(desc);
    FrameConstants frame{};
    RE::NiPoint3 eye;
    if (!See(frame, eye, width, height)) return;

    ComPtr<ID3D11Device> device;
    context->GetDevice(&device);
    const SavedState saved(context);
    if (logCost) settleCost.Begin(device.Get(), context);
    Begin(context, frame);
    const D3D11_VIEWPORT full{0, 0, width, height, 0, 1};
    constexpr float blendFactor[4]{};
    ID3D11ShaderResourceView* views[]{depth, gpu.maskView.Get(), gpu.noise.Get(), nullptr, nullptr, normal};
    context->OMSetRenderTargets(1, &target, nullptr);
    context->OMSetBlendState(gpu.settle.Get(), blendFactor, ~0u);
    context->RSSetViewports(1, &full);
    context->VSSetShader(gpu.screenVertex.Get(), nullptr, 0);
    context->PSSetShader(gpu.settlePixel.Get(), nullptr, 0);
    context->PSSetShaderResources(0, 6, views);
    context->Draw(3, 0);
    if (logCost) settleCost.End(context);
}

// Weather colors are stored in gamma; the scene is lit in linear light, each part scaled by the weather's image space.
void Light(float (&out)[4], const RE::NiColor& color, float scale, float w)
{
    const auto linear = [&](float value) { return std::pow(std::max(value, 0.0F), 2.2F) * scale; };
    Put(out, linear(color.r), linear(color.g), linear(color.b), w);
}

void Shape(StormShape& out, const Storm& storm, const RE::NiPoint3& eye)
{
    const auto& build = kBuilds[static_cast<std::size_t>(storm.kind)];
    const auto color = ColorOf(storm.kind, storm.color);
    const auto x = static_cast<float>(storm.x - eye.x), y = static_cast<float>(storm.y - eye.y);
    const float wind = std::max(std::hypot(storm.wind[0], storm.wind[1]), 1.0F);
    const auto seat = [&](int shift) { return static_cast<float>(storm.seed >> shift & 0xFF) / 256; };
    const auto turn = static_cast<float>(std::fmod(seconds * 0.0021, 1.0));
    Put(out.place, x, y, storm.ground - eye.z, storm.radius);
    Put(out.heights, storm.base - eye.z, storm.top - eye.z, std::clamp(storm.density, 0.0F, 1.0F) * build.thickness / storm.radius, seat(0));
    Put(out.color, color.r, color.g, color.b, build.cloud);
    Put(out.cloud, std::lerp(color.r, 0.92F, build.white), std::lerp(color.g, 0.92F, build.white), std::lerp(color.b, 0.92F, build.white));
    const bool hurricane = storm.kind == Kind::hurricane;
    const auto spin = static_cast<float>(std::fmod(seconds * 0.006, XM_2PI)) + seat(0) * XM_2PI;
    if (hurricane) Put(out.parts, build.veil, 0, std::cos(spin), -std::sin(spin));
    else Put(out.parts, build.veil, build.wall, 0.3F * storm.wind[0] / wind, 0.3F * storm.wind[1] / wind);
    const auto flash = FlashOf(storm, seconds);
    const float low = storm.base > storm.ground + 1 ? storm.base : storm.ground;
    Put(out.flash, x + flash.x * storm.radius, y + flash.y * storm.radius, std::lerp(low, storm.top, flash.z) - eye.z, flash.strength * storm.density * kFlash);
    Put(out.scroll, seat(8) + turn, seat(16), seat(24) - turn, hurricane ? 1.0F : 0.0F);
}

void Shape(FunnelShape& out, const Storm& storm, const RE::NiPoint3& eye)
{
    const auto color = ColorOf(storm.kind, storm.color);
    const auto seat = [&](int shift) { return static_cast<float>(storm.seed >> shift & 0xFF) / 256; };
    // Its head reaches into the cloud and goes ahead of its foot.
    const float tall = (storm.base - storm.ground) * 1.12F, lean = 0.15F * tall / std::max(std::hypot(storm.wind[0], storm.wind[1]), 300.0F);
    Put(out.place, static_cast<float>(storm.x - eye.x), static_cast<float>(storm.y - eye.y), storm.ground - eye.z, storm.radius);
    Put(out.shape, tall, storm.wind[0] * lean, storm.wind[1] * lean, std::clamp(storm.density, 0.0F, 1.0F) * kBuilds[static_cast<std::size_t>(storm.kind)].thickness);
    Put(out.color, color.r, color.g, color.b, static_cast<float>(std::fmod(seconds * 2.4 + seat(0) * XM_2PI, XM_2PI)));
    Put(out.sway, static_cast<float>(std::fmod(seconds * 0.31 + seat(8) * XM_2PI, XM_2PI)), static_cast<float>(std::fmod(seconds * 0.23 + seat(16) * XM_2PI, XM_2PI)),
        seat(24), static_cast<float>(std::fmod(seconds * 0.11, 1.0)));
}

// Lightning over the finished scene: its light on the land first, then the bolt itself.
void Lighten(ID3D11DeviceContext* context, ID3D11ShaderResourceView* depth, const std::vector<Struck>& struck, const RE::NiPoint3& eye, const FrameConstants& frame)
{
    const auto* manager = RE::BSGraphics::RenderTargetManager::GetSingleton();
    const auto view = [&](RE::BSGraphics::RenderTargetID id) {
        return reinterpret_cast<ID3D11ShaderResourceView*>(manager->GetRenderTarget(std::to_underlying(id)).srView);
    };
    ID3D11ShaderResourceView* views[]{depth, nullptr, nullptr, view(RE::BSGraphics::RenderTargetID::kGBufferAlbedoSpecular), nullptr,
                                      view(RE::BSGraphics::RenderTargetID::kGBufferNormal)};
    context->PSSetShaderResources(0, 6, views);
    context->VSSetConstantBuffers(1, 1, gpu.bolt.GetAddressOf());
    context->PSSetConstantBuffers(1, 1, gpu.bolt.GetAddressOf());
    // The eye is wide open at night, where the full light of a bolt would only be white.
    const float sky = (frame.skylight[0] + frame.skylight[1] + frame.skylight[2]) / 3, bright = kBolt * std::clamp(std::sqrt(sky / 0.18F), 0.12F, 1.0F);
    for (const auto& [_, bolt, age] : struck) {
        const auto [sparks, light] = StrokeOf(bolt, age);
        if (sparks <= 0 && light < 0.01F) continue;
        BoltConstants constants{};
        Put(constants.foot, static_cast<float>(bolt.x - eye.x) + frame.eye[0], static_cast<float>(bolt.y - eye.y) + frame.eye[1], bolt.ground - eye.z + frame.eye[2],
            bolt.top - bolt.ground);
        Put(constants.light, 0.72F * bright, 0.82F * bright, bright);
        Put(constants.shape, static_cast<float>(bolt.seed & 0xFFFF), 11, light, 0.35F * sparks);
        context->UpdateSubresource(gpu.bolt.Get(), 0, nullptr, &constants, 0, 0);
        if (light >= 0.01F) {
            context->VSSetShader(gpu.screenVertex.Get(), nullptr, 0);
            context->PSSetShader(gpu.flashPixel.Get(), nullptr, 0);
            context->Draw(3, 0);
        }
        context->VSSetShader(gpu.boltVertex.Get(), nullptr, 0);
        context->PSSetShader(gpu.boltPixel.Get(), nullptr, 0);
        context->DrawInstanced(kPieces * 6, kStrands, 0, 0);
    }
    context->VSSetConstantBuffers(1, 1, gpu.fall.GetAddressOf());
    context->PSSetConstantBuffers(1, 1, gpu.fall.GetAddressOf());
}

void Draw(float dt)
{
    std::vector<Layer> current;
    std::vector<Storm> storms;
    std::vector<Struck> struck;
    Settings now;
    {
        const std::scoped_lock lock(mutex);
        Step(layers, dt);
        current = layers;
        now = settings;
        for (auto& one : bolts) one.age += dt;
        std::erase_if(bolts, [](const Struck& one) { return one.age > one.bolt.warning + kBoltSeconds; });
        if (const auto* tes = RE::TES::GetSingleton(); tes && tes->worldSpace) {
            const auto world = tes->worldSpace->GetFormID();
            std::ranges::copy_if(bolts, std::back_inserter(struck), [&](const Struck& one) { return one.world == world; });
            for (const auto& [_, mine] : skies)
                if (now.volumetrics && mine.world == world) storms.insert(storms.end(), mine.storms.begin(), mine.storms.end());
        }
    }
    Lie(current, dt);
    auto* sky = RE::Sky::GetSingleton();
    if ((current.empty() && storms.empty() && struck.empty()) || !now.enabled || !sky || !sky->sun || !sky->sun->light || !Outdoors()) return;
    Blow(current, *sky, dt);
    seconds += dt;

    auto* data = RE::BSGraphics::GetRendererData();
    auto* state = RE::BSGraphics::State::GetSingleton();
    auto* manager = RE::BSGraphics::RenderTargetManager::GetSingleton();
    auto* context = data ? reinterpret_cast<ID3D11DeviceContext*>(data->context) : nullptr;
    if (!context || !state || !manager) return;
    auto* depth = reinterpret_cast<ID3D11ShaderResourceView*>(
        manager->GetDepthStencilTarget(std::to_underlying(RE::BSGraphics::DepthStencilTargetID::kMain)).srViewDepth);
    if (!depth) return;
    ComPtr<ID3D11Device> device;
    context->GetDevice(&device);
    if (!CreateGpu(device.Get())) return Fail("the GPU resources could not be created");

    const SavedState saved(context);
    if (!saved.Target()) return;
    ComPtr<ID3D11Resource> resource;
    saved.Target()->GetResource(&resource);
    ComPtr<ID3D11Texture2D> texture;
    D3D11_TEXTURE2D_DESC desc{};
    if (FAILED(resource.As(&texture))) return;
    texture->GetDesc(&desc);
    if (desc.SampleDesc.Count != 1) return;
    const auto [width, height] = Drawn(desc);
    FrameConstants frame{};
    RE::NiPoint3 eye;
    if (!See(frame, eye, width, height)) return;
    const auto& light = *sky->sun->light;
    const auto& down = light.GetLocalRotate().entry[0];
    Put(frame.sun, -down.x, -down.y, -down.z, HeightOverLand(eye, dt));
    const auto& scales = RE::ImageSpaceManager::GetSingleton()->currentEOFData.baseData.hdrData;
    Light(frame.sunColor, light.diff, light.dimmer * scales.sunlightScale, 0);
    Light(frame.skylight, sky->skyColor[RE::TESWeather::kSkyLower], scales.skyScale, eye.z);
    // What the weather's fog already looks like is what lit air looks like, by day and by night.
    const auto& fog = state->fogState;
    Light(frame.ambient, fog.farHighColor, 1, static_cast<float>(std::fmod(seconds, 3600.0)));
    Put(frame.fogRange, fog.rangeData.x, fog.rangeData.y, fog.rangeData.z, fog.rangeData.w);
    Put(frame.fogHeights, fog.highLowRangeData.x, fog.highLowRangeData.y, fog.highLowRangeData.z, fog.highLowRangeData.w);
    Put(frame.fogCurve, fog.power, fog.clamp, fog.highDensityScale);
    // The nearest storms, front to back.
    const auto distance = [&](const Storm& storm) { return std::hypot(storm.x - eye.x, storm.y - eye.y) - storm.radius; };
    std::ranges::sort(storms, {}, distance);
    const auto split = std::ranges::stable_partition(storms, [](const Storm& storm) { return storm.kind != Kind::tornado; });
    std::vector funnels(split.begin(), split.end());
    storms.erase(split.begin(), split.end());
    storms.resize(std::min(storms.size(), kMaxStorms));
    funnels.resize(std::min(funnels.size(), kMaxFunnels));
    constexpr float kSteps[4]{0, 12, 20, 32}, kStormSteps[4]{0, 10, 16, 26};
    Put(frame.march, kSteps[now.volumetrics], kStormSteps[now.volumetrics], static_cast<float>(storms.size()), static_cast<float>(funnels.size()));
    if (dt > 0 && lastCamera) {
        const auto moved = eye - *lastCamera;
        // A jump is a door or a new world, not motion.
        if (moved.Length() < 1000) Put(frame.cameraMotion, moved.x / dt, moved.y / dt, moved.z / dt);
    }
    lastCamera = eye;
    if (static bool logged = false; logCost && !std::exchange(logged, true))
        spdlog::info("weather: sun ({:.3f} {:.3f} {:.3f}) toward ({:.2f} {:.2f} {:.2f}), air ({:.3f} {:.3f} {:.3f}) to ({:.3f} {:.3f} {:.3f}), wind {:.2f} at {:.2f}",
                     frame.sunColor[0], frame.sunColor[1], frame.sunColor[2], frame.sun[0], frame.sun[1], frame.sun[2], fog.nearHighColor.r, fog.nearHighColor.g,
                     fog.nearHighColor.b, fog.farHighColor.r, fog.farHighColor.g, fog.farHighColor.b, sky->windSpeed, sky->windAngle);

    VolumeConstants volumes{};
    std::size_t air = 0;
    for (const auto& layer : current) {
        const float amount = layer.shown * std::clamp(layer.fall.haze, 0.0F, 1.0F) * now.density;
        if (amount <= 0 || air == kAirLayers) continue;
        const auto& look = LookOf(layer.fall.kind);
        const auto color = ColorOf(layer.fall.kind, layer.fall.color);
        const auto& drift = DriftOf(layer);
        Put(volumes.air[air].color, color.r, color.g, color.b, amount / look.sight);
        // From the camera to where the gust pattern stands, kept small by its repeat.
        Put(volumes.air[air].scroll, static_cast<float>(std::fmod(eye.x - drift.travel[1][0], kNoiseTile)),
            static_cast<float>(std::fmod(eye.y - drift.travel[1][1], kNoiseTile)), static_cast<float>(std::fmod(eye.z, kNoiseTile)), look.hazeHeight);
        ++air;
    }

    for (std::size_t i = 0; i < storms.size(); ++i) {
        Shape(volumes.storms[i], storms[i], eye);
        // A bolt to the ground lights the cloud it leaves.
        for (const auto& [_, bolt, age] : struck)
            if (const float lit = StrokeOf(bolt, age).light * kFlash; lit > volumes.storms[i].flash[3] && std::hypot(bolt.x - storms[i].x, bolt.y - storms[i].y) < storms[i].radius)
                Put(volumes.storms[i].flash, static_cast<float>(bolt.x - eye.x), static_cast<float>(bolt.y - eye.y), bolt.top - eye.z, lit);
    }
    for (std::size_t i = 0; i < funnels.size(); ++i) Shape(volumes.funnels[i], funnels[i], eye);
    const bool march = now.volumetrics && (air || !storms.empty() || !funnels.empty());

    if (logCost) cost.Begin(device.Get(), context);
    Begin(context, frame);
    auto* target = saved.Target();
    constexpr float blendFactor[4]{};

    if (march) {
        const auto quarter = [](float size) { return static_cast<UINT>(std::ceil(size / 4)); };
        if (!SizeAir(device.Get(), quarter(static_cast<float>(desc.Width)), quarter(static_cast<float>(desc.Height)))) return Fail("the air's targets could not be created");
        context->UpdateSubresource(gpu.volumes.Get(), 0, nullptr, &volumes, 0, 0);
        const D3D11_VIEWPORT quarterSize{0, 0, std::ceil(width / 4), std::ceil(height / 4), 0, 1};
        context->VSSetShader(gpu.screenVertex.Get(), nullptr, 0);
        context->OMSetBlendState(nullptr, blendFactor, ~0u);
        context->RSSetViewports(1, &quarterSize);
        const auto pass = [&](ID3D11PixelShader* shader, int from, int to) {
            ID3D11RenderTargetView* targets[]{gpu.light[to].Get(), gpu.depth[to].Get()};
            ID3D11ShaderResourceView* views[]{depth, gpu.maskView.Get(), gpu.noise.Get(), from < 0 ? nullptr : gpu.lightView[from].Get(),
                                              from < 0 ? nullptr : gpu.depthView[from].Get()};
            context->PSSetShaderResources(0, 5, views);
            context->OMSetRenderTargets(2, targets, nullptr);
            // The other pair may still be bound for reading from the frame before.
            context->PSSetShaderResources(0, 5, views);
            context->PSSetShader(shader, nullptr, 0);
            context->Draw(3, 0);
        };
        pass(gpu.airPixel.Get(), -1, 0);
        pass(gpu.smoothPixel.Get(), 0, 1);
        context->OMSetRenderTargets(1, &target, nullptr);
        ID3D11ShaderResourceView* views[]{depth, nullptr, nullptr, gpu.lightView[1].Get(), gpu.depthView[1].Get()};
        context->PSSetShaderResources(0, 5, views);
        context->PSSetShader(gpu.composePixel.Get(), nullptr, 0);
        context->OMSetBlendState(gpu.compose.Get(), blendFactor, ~0u);
    }

    const D3D11_VIEWPORT full{0, 0, width, height, 0, 1};
    context->RSSetViewports(1, &full);
    if (march) context->Draw(3, 0);

    context->OMSetRenderTargets(1, &target, nullptr);
    context->OMSetBlendState(gpu.over.Get(), blendFactor, ~0u);
    if (!struck.empty()) Lighten(context, depth, struck, eye, frame);
    context->VSSetShader(gpu.fallVertex.Get(), nullptr, 0);
    context->PSSetShader(gpu.fallPixel.Get(), nullptr, 0);
    ID3D11ShaderResourceView* views[]{depth, gpu.maskView.Get()};
    context->PSSetShaderResources(0, 2, views);
    context->VSSetShaderResources(0, 2, views);
    for (const auto& layer : current) {
        const auto& look = LookOf(layer.fall.kind);
        const auto color = ColorOf(layer.fall.kind, layer.fall.color);
        const auto& drift = DriftOf(layer);
        for (const float box : {look.count > 0 ? kMaskWidth / 2 / kFarBox : 0, look.count > 0 ? kMaskWidth / 2 : 0}) {
            const auto count = static_cast<UINT>(look.count * layer.shown * now.density);
            if (box <= 0 || !count) continue;
            FallConstants fall{};
            const bool outer = box > kMaskWidth / 3;
            Put(fall.color, color.r, color.g, color.b, look.alpha);
            Put(fall.shape, box, look.size * (outer ? 1.5F : 1.0F), look.flutter, look.shutter);
            const double wrap = 2.0 * box;
            const auto cell = [&](float at, float ahead) { return static_cast<float>(std::fmod((static_cast<double>(at) + ahead * box * 0.6) / wrap, 1.0)); };
            Put(fall.cell, cell(eye.x, frame.forward[0]), cell(eye.y, frame.forward[1]), cell(eye.z, frame.forward[2]), frame.ambient[3]);
            for (int i = 0; i < 4; ++i) {
                Put(fall.travel[i], static_cast<float>(std::fmod(drift.travel[i][0] / wrap, 1.0)), static_cast<float>(std::fmod(drift.travel[i][1] / wrap, 1.0)),
                    static_cast<float>(std::fmod(drift.travel[i][2] / wrap, 1.0)));
                Put(fall.velocity[i], drift.wind[0] * look.windShare * kPaces[i], drift.wind[1] * look.windShare * kPaces[i], -look.fall * kPaces[i]);
            }
            context->UpdateSubresource(gpu.fall.Get(), 0, nullptr, &fall, 0, 0);
            context->DrawInstanced(6, count, 0, 0);
        }
    }
    if (logCost) cost.End(context);
}

using LightsFn = void (*)(void*);
LightsFn originalLights{};

void Lights(void* self)
{
    if (!failed && shadersReady) Settle();
    originalLights(self);
}

using ForwardFn = void (*)(void*);
ForwardFn originalForward{};

// Everything the scene's depth covers is drawn; exposure, bloom, tone mapping, TAA and upscaling come after.
void Forward(void* self)
{
    originalForward(self);
    if (failed || !shadersReady) return;
    try {
        Draw(std::clamp(RE::BSTimer::QGameDeltaTime(), 0.0F, 0.25F));
    } catch (const std::exception& e) {
        Fail(e.what());
    }
}

// Nothing runs in a plain game: only once a mod asks for weather.
void Start()
{
    static std::once_flag once;
    std::call_once(once, [] {
        const hooks::Hook wanted[]{{RE::ID::DrawWorld::Forward, &Forward, reinterpret_cast<void**>(&originalForward)},
                                   {RE::ID::Precipitation::RenderOcclusionMap, &RenderMask, reinterpret_cast<void**>(&originalRenderMask)},
                                   {RE::ID::DrawWorld::DeferredLightsImpl, &Lights, reinterpret_cast<void**>(&originalLights)},
                                   {ids::Weather::DoQuery, &DoQuery, reinterpret_cast<void**>(&originalDoQuery)}};
        if (!hooks::Install(wanted, "weather")) return;
        std::thread([] {
            try {
                Prepare();
                shadersReady = true;
            } catch (const std::exception& e) {
                Fail(e.what());
            }
        }).detach();
    });
}

void SetFall(const char* owner, const Fall* fall, float fade)
{
    if (!owner || (fall && !Valid(*fall))) return;
    {
        const std::scoped_lock lock(mutex);
        Request(layers, owner, fall, fade);
    }
    if (fade <= 0) lieNow = true;
    if (fall) Start();
}

void SetStorms(const char* owner, std::uint32_t world, std::span<const Storm> storms)
{
    if (!owner) return;
    Sky sky{world};
    std::ranges::copy_if(storms, std::back_inserter(sky.storms), [](const Storm& storm) { return Valid(storm) && storm.density > 0; });
    if (!sky.storms.empty()) Start();
    const std::scoped_lock lock(mutex);
    skies.insert_or_assign(owner, std::move(sky));
}

void Strike(std::uint32_t world, const Bolt& bolt)
{
    if (!Valid(bolt)) return;
    Start();
    const std::scoped_lock lock(mutex);
    bolts.push_back({world, bolt});
}
}

Settings ReadSettings()
{
    const auto toml = FrameworkToml().Load();
    constexpr Settings defaults;
    const std::scoped_lock lock(mutex);
    settings = Sanitize({toml.GetBool("Weather", "bEnabled", defaults.enabled), static_cast<float>(toml.GetFloat("Weather", "fDensity", defaults.density)),
                         static_cast<int>(toml.GetInt("Weather", "iVolumetrics", defaults.volumetrics))});
    logCost = toml.GetBool("Weather", "devLogCost", false);
    return settings;
}

void Publish()
{
    static constexpr Api api{sizeof(Api), &SetFall, &SetStorms, &Strike};
    ReadSettings();
    api::Publish(kApi, &api);
}
}
