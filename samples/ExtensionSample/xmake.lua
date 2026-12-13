-- Builds the sample against the framework it sits in. Run `xmake -P .` in this folder: without -P xmake takes the framework
-- for the project. In your own repository, add the framework as a submodule and point `framework` at it (docs/authors/ui.md).
local framework = path.join(os.scriptdir(), "../..")
includes(path.join(framework, "lib/commonlibf4"))  -- or the CommonLibF4 your plugin already has
includes(path.join(framework, "xmake.lua"))        -- fusionframework_use() and fusionui_use()

set_languages("c++23")
set_encodings("utf-8")
add_rules("mode.releasedbg")
set_defaultmode("releasedbg")

target("ExtensionSample")
    set_version("1.0.0")
    add_rules("commonlibf4.plugin", { name = "ExtensionSample", author = "you" })
    add_files("main.cpp")
    add_includedirs(path.join(framework, "src/tes"))  -- fusionhud/Provider.h, for the Pip-Boy button
    fusionframework_use()
    fusionui_use()
