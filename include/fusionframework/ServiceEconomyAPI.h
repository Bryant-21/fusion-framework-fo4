#pragma once
#include <cstdint>

namespace fusionframework::economy {
inline constexpr char kExport[] = "FusionFramework_GetServiceEconomyAPI";
inline constexpr std::uint32_t kVersion = 1;
inline constexpr std::uint32_t kRepair = 1;
inline constexpr std::uint32_t kNeutral = 10000;

struct Context {
    std::uint32_t size{sizeof(Context)};
    // Nonzero service ID. Use kRepair for equipment repairs or a shared four-byte
    // code for a custom service. Remaining identifiers are runtime FormIDs, zero if absent.
    std::uint32_t service{};
    std::uint32_t player{};
    std::uint32_t vendor{};
    std::uint32_t actorBase{};
    std::uint32_t vendorFaction{};
    std::uint32_t profession{};
    std::uint32_t skill{}; // Service-specific rating, not a FormID.
};

// Return kNeutral for unrelated services, otherwise 1..100000 basis points.
// Zero or an out-of-range answer denies the service. The context is borrowed.
// Register once on the game thread for the process lifetime, using a namespaced ID.
// Evaluation runs synchronously in ascending order. Reentrant evaluation returns zero.
using Provider = std::uint32_t (*)(const Context*) noexcept;
struct API {
    std::uint32_t size;
    std::uint32_t version;
    bool (*add)(const char* uniqueID, std::int32_t order, Provider callback);
    std::uint32_t (*evaluate)(const Context* context);
};
using GetAPI = const API* (*)();

inline const API* Resolve(GetAPI get)
{
    const auto* api = get ? get() : nullptr;
    return api && api->size >= sizeof(API) && api->version == kVersion && api->add && api->evaluate ? api : nullptr;
}
}
