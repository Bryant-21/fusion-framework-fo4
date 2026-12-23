#include "fusionframework/Game.h"
#include "fusionframework/ItemRender.h"
#include "fusionframework/ModelPreview.h"
#include "fusionframework/PlayerUpdate.h"
#include "fusionframework/icons/Collect.h"
#include "fusionframework/icons/RenderRules.h"
#include "ItemRenderInternal.h"

#include <RE/B/BGSObjectInstanceExtra.h>
#include <RE/B/BSTSmartPointer.h>
#include <RE/E/ExtraDataList.h>
#include <RE/T/TESBoundObject.h>
#include <RE/T/TESObjectARMO.h>
#include <RE/T/TESObjectWEAP.h>
#include <spdlog/spdlog.h>

#include <atomic>
#include <chrono>
#include <deque>
#include <future>
#include <mutex>
#include <optional>

namespace fusionframework::itemrender {
namespace {
// Guards the caches and the queue below: callers ask for icons from any thread.
std::mutex mutex;
// Held by Tick and BeforeLoad, which alone use `models` and `rasterJob` and remove from the queue; taken before `mutex`,
// so a render's engine work never keeps a list row waiting.
std::mutex tickMutex;

constexpr const char* kRenderer = "FusionFrameworkIconModel";
struct Request {
    RE::TESBoundObject* item;
    RE::BSTSmartPointer<RE::ExtraDataList> extra;
    std::string key;
    std::uint32_t formID;
    bool side{}, powerArmor{};
};
using Clock = std::chrono::steady_clock;
std::optional<Clock::time_point> firstPoll;
struct RasterResult {
    std::size_t runs;
    Clock::time_point begin, end, finished;
    bool published;
};
struct RasterJob {
    std::string key;
    std::uint32_t formID;
    bool side;
    std::size_t triangles;
    Clock::time_point front, poll, submitted;
    std::future<RasterResult> result;
};
std::optional<ModelPreview> models;
std::deque<Request> pending;
std::chrono::steady_clock::time_point started;
std::atomic<std::uint64_t> loadEpoch{};
std::uint64_t revision{};
icons::RenderedIcons rendered;
icons::IconCache sideRendered{8};
std::uint64_t cacheEpoch{};
// Destroy the future before the cache and mutex used by the worker.
std::optional<RasterJob> rasterJob;

bool Publish(std::uint64_t epoch, bool side, const std::string& key, icons::Icon icon)
{
    const std::lock_guard lock(mutex);
    if (cacheEpoch != epoch) return false;
    if (side) sideRendered.Insert(key, std::move(icon));
    else rendered.Done(key, std::move(icon));
    ++revision;
    return true;
}

RasterResult RenderAndPublish(std::vector<icons::Triangle> triangles, icons::View view,
                              std::string key, bool side, std::uint64_t epoch)
{
    const auto begin = Clock::now();
    auto icon = icons::Rasterize(triangles, view);
    const auto end = Clock::now();
    const auto runs = icon.size();
    const bool published = Publish(epoch, side, key, std::move(icon));
    return {runs, begin, end, Clock::now(), published};
}

// Created form IDs can name different forms after loading another save.
std::string RenderKey(RE::TESBoundObject& item, const RE::ExtraDataList* extra, bool powerArmor)
{
    const auto* armor = item.As<RE::TESObjectARMO>();
    const auto render = icons::RenderOf(item.As<RE::TESObjectWEAP>() != nullptr, armor != nullptr, armor && powerArmor,
                                        armor && (armor->formFlags & 0x4) != 0);  // ARMO's Non-Playable flag
    std::optional<std::uint16_t> index;
    std::vector<icons::ModIndex> mods;
    if (const auto* instance = extra ? extra->GetByType<RE::BGSObjectInstanceExtra>() : nullptr) {
        index = instance->itemIndex;
        // An instance can carry no mod data (a converted Handmade Rifle in a container); GetIndexData doesn't check.
        if (instance->values)
            for (const auto& mod : instance->GetIndexData()) mods.push_back({mod.objectID, mod.index, mod.rank, mod.disabled});
    }
    return icons::RenderKeyOf(render, item.formID, index, mods, item.IsCreated(), loadEpoch.load());
}

// Locked. Bounded so a huge container doesn't queue a minute of renders.
void Queue(RE::TESBoundObject& item, const RE::ExtraDataList* extra, const std::string& key, bool side, bool powerArmor)
{
    if ((side ? sideRendered.Find(key) != nullptr : !rendered.Wanted(key)) ||
        std::ranges::any_of(pending, [&](const Request& request) { return request.key == key && request.side == side; }))
        return;
    if (pending.size() >= 48) {
        if (static bool logged{}; !std::exchange(logged, true)) spdlog::info("item render: {:08X} not queued: 48 renders already wait", item.formID);
        return;
    }
    if (pending.empty()) started = std::chrono::steady_clock::now();
    pending.push_back({&item, RE::BSTSmartPointer<RE::ExtraDataList>{const_cast<RE::ExtraDataList*>(extra)}, key, item.formID, side, powerArmor});
}

// Under `tickMutex` only. `started` is steady meanwhile: it moves only on a push to an empty queue or a pop.
bool Generate(const Request& request)
{
    if (rasterJob) {
        if (rasterJob->result.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
        auto job = std::move(*rasterJob);
        rasterJob.reset();
        auto result = job.result.get();
        const auto collected = Clock::now();
        const auto us = [](Clock::duration delta) {
            return std::chrono::duration_cast<std::chrono::microseconds>(delta).count();
        };
        spdlog::info("item render: {:08X} triangles={} runs={} {}us{} frontWaitUs={} modelUs={} dispatchUs={} rasterUs={} publishUs={} collectUs={} side={} published={}",
            job.formID, job.triangles, result.runs, us(result.finished - job.submitted), result.runs ? "" : " (empty)",
            us(job.poll - job.front), us(job.submitted - job.poll), us(result.begin - job.submitted),
            us(result.end - result.begin), us(result.finished - result.end), us(collected - result.end), job.side, result.published);
    }
    if (!models) models.emplace();
    if (RE::TESForm::GetFormByID<RE::TESBoundObject>(request.formID) != request.item ||
        RenderKey(*request.item, request.extra.get(), request.powerArmor) != request.key) {
        models->Unload();
        spdlog::info("item render: {:08X} dropped: its form or key changed while it waited", request.formID);
        // A list waiting on the old key asks again only when the revision moves.
        const std::lock_guard lock(mutex);
        ++revision;
        return true;
    }
    std::uint64_t epoch;
    {
        const std::lock_guard lock(mutex);
        epoch = cacheEpoch;
        if (request.side ? sideRendered.Find(request.key) != nullptr : !rendered.Wanted(request.key)) return true;
    }
    if (!firstPoll) firstPoll = Clock::now();
    auto* model = models->PollModel(request.item, request.extra.get(), kRenderer);
    const bool waiting = std::chrono::steady_clock::now() - started < std::chrono::seconds(3);
    if (!model && waiting) return false;
    std::vector<icons::Triangle> triangles, effects;
    bool loading{};
    const bool readable = model && icons::Collect(*model, icons::ModelSpace(), triangles, loading, &effects);
    if (triangles.empty()) triangles = std::move(effects);
    // Caching that first poll as unreadable left the Pipe Pistol and baton without a picture for the session.
    if (!readable && loading && waiting) return false;
    models->Unload();
    if (readable) {
        const auto view = request.side ? icons::View::Side
                          : request.item->As<RE::TESObjectWEAP>() ? icons::View::Diagonal : icons::View::Front;
        if (view == icons::View::Front && icons::LiesFlat(triangles)) icons::TopForFront(triangles);
        rasterJob.emplace(RasterJob{request.key, request.formID, request.side, triangles.size(), started, *firstPoll, Clock::now(),
            std::async(std::launch::async, RenderAndPublish, std::move(triangles), view, request.key, request.side, epoch)});
        return false;
    }
    spdlog::info("item render: {:08X} has no readable static model ({})", request.formID, model ? "no shapes" : "model did not load");
    Publish(epoch, request.side, request.key, {});
    return true;
}
}

std::string Key(RE::TESBoundObject& item, const RE::ExtraDataList* extra, bool powerArmor, bool request)
{
    const auto key = RenderKey(item, extra, powerArmor);
    if (!key.empty() && request) {
        const std::lock_guard lock(mutex);
        Queue(item, extra, key, false, powerArmor);
    }
    return key;
}

Lookup Find(std::string_view key, int grid)
{
    if (key.empty()) return {};
    if (grid != icons::kListIconSize && grid != icons::kArmorIconSize) grid = icons::kListIconSize;
    const std::lock_guard lock(mutex);
    const auto* icon = rendered.OnGrid(std::string(key), grid);
    return icon ? Lookup{true, false, *icon} : Lookup{true, true, {}};
}

Lookup Side(RE::TESBoundObject& item, const RE::ExtraDataList* extra)
{
    if (!item.As<RE::TESObjectWEAP>()) return {};
    const auto key = RenderKey(item, extra, false);
    if (key.empty()) return {};
    const std::lock_guard lock(mutex);
    if (const auto* icon = sideRendered.Find(key)) return {true, false, *icon};
    Queue(item, extra, key, true, false);
    return {true, true, {}};
}

std::uint64_t Revision()
{
    const std::lock_guard lock(mutex);
    return revision;
}

bool Rendering()
{
    const std::lock_guard lock(mutex);
    return !pending.empty();
}

void Rebuild()
{
    const std::lock_guard lock(mutex);
    ++cacheEpoch;
    rendered = {};
    sideRendered = icons::IconCache{8};
    ++revision;
}

void Tick()
{
    const std::lock_guard working(tickMutex);
    if (icons::StepFront(mutex, pending, Generate, [] { firstPoll.reset(); started = Clock::now(); }) && models) models->Close();
}

void Install()
{
    player::OnUpdate(800, [](RE::PlayerCharacter*, float) {
        if (Rendering()) Tick();
    });
}

void BeforeLoad()
{
    const std::lock_guard working(tickMutex);
    if (models) models->Close();
    const std::lock_guard lock(mutex);
    firstPoll.reset();
    pending.clear();
    ++cacheEpoch;
    ++loadEpoch;
}
}
