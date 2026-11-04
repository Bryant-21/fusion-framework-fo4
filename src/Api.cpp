#include "fusionframework/Api.h"

#include <map>
#include <mutex>
#include <string>

namespace fusionframework::api {
namespace {
std::mutex mutex;
std::map<std::string, const void*, std::less<>> tables;
}

void Publish(std::string_view name, const void* table)
{
    const std::scoped_lock lock(mutex);
    tables.insert_or_assign(std::string(name), table);
}

const void* Find(std::string_view name)
{
    const std::scoped_lock lock(mutex);
    const auto found = tables.find(name);
    return found != tables.end() ? found->second : nullptr;
}
}
