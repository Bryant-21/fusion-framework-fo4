// CMake only: with xmake the commonlibf4.plugin rule writes this.
#include <F4SE/F4SE.h>

F4SE_PLUGIN_VERSION = []() noexcept {
    F4SE::PluginVersionData version{};
    version.PluginVersion({1, 0, 0, 0});
    version.PluginName("ExtensionSample");
    version.AuthorName("you");
    version.UsesAddressLibrary(true);
    version.UsesAddressLibraryNG(true);
    version.IsLayoutDependent(true);
    version.IsLayoutDependentNG(true);
    version.CompatibleVersions({F4SE::RUNTIME_LATEST});
    return version;
}();
