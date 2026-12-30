#include "fusionframework/Game.h"
#include "fusionframework/Paths.h"
#include "fusionframework/tes/ChildWorldLodRules.h"

#include "ConvertedPlugins.h"

#include <fstream>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace fusionframework::tes {
bool IsConvertedPlugin(const RE::TESFile& file)
{
    static std::mutex lock;
    static std::unordered_map<std::string, bool> known;
    const std::scoped_lock guard{lock};
    const std::string name{file.GetFilename()};
    if (const auto it = known.find(name); it != known.end()) return it->second;
    std::vector<std::uint8_t> header(64 * 1024);
    std::ifstream stream{paths::GameRoot() / "Data" / name, std::ios::binary};
    stream.read(reinterpret_cast<char*>(header.data()), static_cast<std::streamsize>(header.size()));
    header.resize(static_cast<std::size_t>(stream.gcount()));
    const auto author = rules::PluginAuthor(header);
    return known[name] = author && rules::IsConvertedPluginAuthor(*author);
}
}
