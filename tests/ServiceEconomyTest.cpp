#include "fusionframework/ServiceEconomyAPI.h"
#include <cassert>

using namespace fusionframework::economy;
extern "C" const API* FusionFramework_GetServiceEconomyAPI();

int main()
{
    const auto* api = Resolve(FusionFramework_GetServiceEconomyAPI);
    assert(api && !Resolve(nullptr));
    Context context{.service = kRepair};
    assert(api->evaluate(&context) == kNeutral);
    assert(!api->add("", 1, nullptr));
    const auto discount = [](const Context* c) noexcept -> std::uint32_t {
        return c->service == kRepair ? 7500u : kNeutral;
    };
    assert(api->add("example.discount", 20, discount));
    assert(!api->add("example.discount", 40, discount));
    assert(api->add("example.local", 10, [](const Context* c) noexcept -> std::uint32_t {
        return c->vendor == 42 ? 0u : 12000u;
    }));
    assert(api->evaluate(&context) == 9000);
    context.service = 0x4845414C;
    assert(api->evaluate(&context) == 12000);
    context.vendor = 42;
    assert(api->evaluate(&context) == 0);
    context.vendor = 1;
    context.size = 4;
    assert(api->evaluate(&context) == 0);
}
