#include "fusionframework/Game.h"
#include "fusionframework/CoSave.h"

#include <algorithm>
#include <mutex>
#include <vector>

namespace fusionframework::cosave {
namespace {
struct Kept {
    std::uint32_t type{}, version{};
    std::vector<std::uint8_t> bytes;
};

std::vector<Handler> handlers;
std::vector<std::uint32_t> retiredTags;
std::mutex keptMutex;
std::vector<Kept> kept;

void Save(const F4SE::SerializationInterface* serial)
{
    for (const auto& handler : handlers)
        if (handler.save) handler.save(serial);
    const std::scoped_lock lock(keptMutex);
    for (const auto& record : kept) {
        if (!serial->OpenRecord(record.type, record.version) ||
            !serial->WriteRecordData(record.bytes.data(), static_cast<std::uint32_t>(record.bytes.size())))
            spdlog::error("co-save: could not keep record {:08X}", record.type);
    }
}

void Revert(const F4SE::SerializationInterface*)
{
    for (const auto& handler : handlers)
        if (handler.revert) handler.revert();
    const std::scoped_lock lock(keptMutex);
    kept.clear();
}

void Load(const F4SE::SerializationInterface* serial)
{
    Revert(serial);
    std::uint32_t type{}, version{}, length{};
    while (serial->GetNextRecordInfo(type, version, length)) {
        if (std::ranges::any_of(handlers, [&](const Handler& handler) {
                return handler.load && handler.load(serial, type, version, length);
            }))
            continue;
        if (std::ranges::contains(retiredTags, type)) continue;
        Kept record{type, version, std::vector<std::uint8_t>(length)};
        if (serial->ReadRecordData(record.bytes.data(), length) != length) {
            spdlog::error("co-save: record {:08X} is truncated; dropped", type);
            continue;
        }
        const std::scoped_lock lock(keptMutex);
        kept.push_back(std::move(record));
    }
}
}

void Add(const Handler& handler)
{
    handlers.push_back(handler);
}

bool Register(std::uint32_t id, std::initializer_list<std::uint32_t> retired)
{
    auto* serial = F4SE::GetSerializationInterface();
    if (!serial) return false;
    retiredTags.assign(retired);
    serial->SetUniqueID(id);
    serial->SetSaveCallback(Save);
    serial->SetLoadCallback(Load);
    serial->SetRevertCallback(Revert);
    return true;
}
}
