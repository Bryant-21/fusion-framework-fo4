#include "fusionframework/ServiceEconomyAPI.h"
#include "Ordered.h"
#include <algorithm>
#include <cmath>
#include <mutex>
#include <string>
#include <unordered_set>

namespace {
using namespace fusionframework::economy;
fusionframework::detail::Ordered<Provider> providers;
std::mutex identifiersMutex;
std::unordered_set<std::string> identifiers;

bool Add(const char* id, std::int32_t order, Provider provider)
{
    if (!id || !*id || !provider) return false;
    if (const std::scoped_lock lock(identifiersMutex); !identifiers.emplace(id).second) return false;
    providers.Add(order, provider);
    return true;
}

std::uint32_t Evaluate(const Context* context)
{
    static thread_local bool running{};
    if (!context || context->size < sizeof(Context) || !context->service || running) return 0;
    running = true;
    double result = kNeutral;
    providers.ForEach([&](Provider provider) {
        if (!result) return;
        const auto value = provider(context);
        if (!value || value > 10 * kNeutral) result = 0;
        else result *= double(value) / kNeutral;
    });
    running = false;
    if (!result || !std::isfinite(result)) return 0;
    return static_cast<std::uint32_t>(std::clamp(std::round(result), 1.0, 10.0 * kNeutral));
}
}

extern "C" __declspec(dllexport) const fusionframework::economy::API* FusionFramework_GetServiceEconomyAPI()
{
    static const fusionframework::economy::API api{sizeof(api), fusionframework::economy::kVersion, Add, Evaluate};
    return &api;
}
