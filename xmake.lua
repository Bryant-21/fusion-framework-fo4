local fusionframework_root = os.scriptdir()
local fusionui_root = path.join(fusionframework_root, "ui")
local fusionframework_minhook = path.absolute("vendor/minhook", fusionframework_root)
local fusionframework_standalone = os.projectdir() == fusionframework_root

if fusionframework_standalone then
    includes(os.getenv("COMMONLIBF4_DIR") or "lib/commonlibf4")
    set_project("fusion-framework-fo4")
    set_languages("c++23")
    set_encodings("utf-8")
    set_warnings("allextra")
    add_rules("mode.debug", "mode.releasedbg")
    set_defaultmode("releasedbg")
end

function fusionframework_minhook_dir()
    return fusionframework_minhook
end

target("fusion-framework-minhook")
    set_kind("static")
    set_default(false)
    add_files(path.join(fusionframework_minhook, "src/buffer.c"), path.join(fusionframework_minhook, "src/hook.c"),
        path.join(fusionframework_minhook, "src/trampoline.c"), path.join(fusionframework_minhook, "src/hde/hde64.c"))
    add_includedirs(path.join(fusionframework_minhook, "include"), { public = true })
target_end()

add_requires("toml11 v4.4.0")
add_requires("nlohmann_json")
add_requires("imgui v1.92.7", { configs = { dx11 = true } })
add_requires("stb")
add_requires("libdeflate")

local function fusionui_dirs()
    add_includedirs(path.join(fusionframework_root, "include"), path.join(fusionui_root, "src"))
    add_defines("NOMINMAX")
end

rule("fusionui.version")
    on_load(function (target)
        local version = target:values("fusionui.version")
        local file = target:values("fusionui.version_file")
        if not version and file and os.isfile(file) then
            version = io.readfile(file):match(target:values("fusionui.version_pattern"))
        end
        version = version or target:version()
        if version then target:add("defines", 'FUSIONUI_MOD_VERSION="' .. version .. '"') end
    end)
rule_end()

local fusionui_game_sources = {"src/core/*.cpp", "src/client/*.cpp", "src/kit/*.cpp", "src/game/*.cpp", "src/modern/*.cpp",
    "src/fo4/*.cpp", "src/styles/*/*.cpp", "src/screens/*.cpp", "src/perf/*.cpp"}

rule("fusionui.map-icons")
    before_build(function ()
        for _, file in ipairs({"map.json", "map.dds"}) do
            assert(os.isfile(path.join(fusionui_root, "assets/icons", file)),
                "Required runtime map atlas is missing from this source snapshot" .. fusionui_root)
        end
    end)
rule_end()

rule("fusion.exports")
    on_config(function (target)
        target:add("shflags", "/DEF:" .. path.join(target:autogendir(), "rules", "fusion", "exports.def"), { force = true })
    end)
    before_link(function (target)
        import("lib.detect.find_tool")
        import("core.tool.toolchain")
        import("core.project.depend")
        local conf = target:extraconf("rules", "fusion.exports") or {}
        local inputs = table.join(target:objectfiles())
        for _, name in ipairs(table.wrap(conf.packages)) do
            local pkg = assert(target:pkg(name), "fusion.exports: package " .. name .. " is not added to " .. target:name())
            for _, dir in ipairs(table.wrap(pkg:get("linkdirs"))) do
                for _, link in ipairs(table.wrap(pkg:get("links"))) do
                    local lib = path.join(dir, link .. ".lib")
                    if os.isfile(lib) then table.insert(inputs, lib) end
                end
            end
        end
        local deffile = path.join(target:autogendir(), "rules", "fusion", "exports.def")
        depend.on_changed(function ()
            local msvc = toolchain.load("msvc", { plat = target:plat(), arch = target:arch() })
            local dumpbin = assert(find_tool("dumpbin", { envs = msvc:runenvs() }), "fusion.exports: dumpbin not found")
            local function qualified(undecorated)
                local out, depth = {}, 0
                for c in undecorated:gmatch(".") do
                    if c == "<" or c == "(" then depth = depth + 1
                    elseif (c == ">" or c == ")") and depth > 0 then depth = depth - 1
                    elseif depth == 0 then table.insert(out, c) end
                end
                local words = table.concat(out):trim():split("%s+")
                return words[#words]
            end
            local exports = {}
            for _, input in ipairs(inputs) do
                local listing = input:find("%.rc%.obj$") and "" or os.iorunv(dumpbin.program, { "/symbols", "/nologo", input })
                for line in listing:gmatch("[^\r\n]+") do
                    local call, symbol, rest = line:match("SECT%x+%s+notype%s*(%(?%)?)%s+External%s+| (%S+)%s*(.*)$")
                    if symbol then
                        local name = rest:startswith("(") and qualified(rest:sub(2, -2)) or symbol
                        for _, prefix in ipairs(conf.prefixes) do
                            if name and name:startswith(prefix) and not name:find("`", 1, true) then
                                exports[symbol] = call == ""
                                break
                            end
                        end
                    end
                end
            end
            local lines = { "EXPORTS" }
            for _, symbol in ipairs(table.orderkeys(exports)) do
                table.insert(lines, "    " .. symbol .. (exports[symbol] and " DATA" or ""))
            end
            assert(#lines < 65536, "fusion.exports: more than 65535 exports in " .. target:name())
            io.writefile(deffile, table.concat(lines, "\n") .. "\n")
        end, { dependfile = deffile .. ".d", files = inputs, changed = target:is_rebuilt() })
    end)
rule_end()

rule("fusion.version_header")
    on_load(function (target)
        local file, prefix = table.unpack(target:values("fusion.version_header"))
        local text = io.readfile(file)
        local function part(name)
            return assert(text:match("#define%s+" .. prefix .. "_" .. name .. "%s+(%d+)"), file .. ": no " .. prefix .. "_" .. name)
        end
        target:set("version", part("MAJOR") .. "." .. part("MINOR") .. "." .. part("PATCH"))
    end)
rule_end()

if fusionframework_standalone then
    target("fusion-backup-registration-test")
        set_kind("binary")
        set_default(false)
        add_cxxflags("/utf-8", { force = true })
        add_includedirs(path.join(fusionframework_root, "include"), path.join(fusionui_root, "src"))
        add_files(path.join(fusionframework_root, "tests/SettingsBackupRegistration.cpp"), path.join(fusionframework_root, "src/Config.cpp"),
            path.join(fusionframework_root, "src/ConfigStore.cpp"), path.join(fusionui_root, "src/core/SettingsBackups.cpp"))
        add_packages("toml11", "spdlog")
    target_end()
end

target("FusionFramework")
    add_rules("fusion.version_header")
    set_values("fusion.version_header", path.join(fusionframework_root, "include/fusionframework/Version.h"), "FUSIONFRAMEWORK_VERSION")
    add_cxxflags("/utf-8", { force = true })
    add_rules("commonlibf4.plugin", {
        name = "FusionFramework",
        author = "B21",
        description = "Shared runtime core and UI for B21 F4SE plugins"
    })
    add_rules("fusion.exports", { prefixes = { "fusionframework::", "fusionui::", "FUSIONUI_", "Im", "ig" }, packages = { "imgui" } })
    add_rules("fusionui.map-icons")
    set_default(fusionframework_standalone)
    fusionui_dirs()
    add_files(path.join(fusionframework_root, "src/*.cpp"), path.join(fusionframework_root, "src/fixes/*.cpp"),
        path.join(fusionframework_root, "src/archives/*.cpp"), path.join(fusionframework_root, "src/tes/*.cpp"),
        path.join(fusionframework_root, "src/animation/*.cpp"), path.join(fusionframework_root, "src/music/*.cpp"),
        path.join(fusionframework_root, "src/modelswap/*.cpp"), path.join(fusionframework_root, "src/loadscreens/*.cpp"),
        path.join(fusionframework_root, "src/terrain/*.cpp"), path.join(fusionframework_root, "src/sky/*.cpp"),
        path.join(fusionframework_root, "src/origins/*.cpp"), path.join(fusionframework_root, "src/reputation/*.cpp"),
        path.join(fusionframework_root, "src/stash/*.cpp"), path.join(fusionframework_root, "src/powerarmor/*.cpp"),
        path.join(fusionframework_root, "src/weather/*.cpp"), path.join(fusionframework_root, "src/lightlod/*.cpp"))
    add_files(path.join(fusionframework_root, "src/consumer/Hooks.cpp"),
        path.join(fusionframework_root, "src/consumer/Task.cpp"), path.join(fusionframework_root, "src/consumer/ActorValues.cpp"),
        path.join(fusionframework_root, "src/consumer/PapyrusCompat.cpp"))
    for _, pattern in ipairs(fusionui_game_sources) do add_files(path.join(fusionui_root, pattern)) end
    add_deps("fusion-framework-minhook")
    add_packages("toml11", "nlohmann_json", "imgui", "stb", "libdeflate")
    add_syslinks("d3d11", "d3dcompiler", "dxgi", "user32", "psapi", "shell32", "ole32", "version", "shcore", "synchronization")
    add_rules("utils.bin2c", { extensions = { ".toml", ".hlsl" } })
    add_files(path.join(fusionframework_root, "FusionFramework.toml"), path.join(fusionframework_root, "src/weather/*.hlsl"),
        path.join(fusionframework_root, "src/lightlod/*.hlsl"))
    add_shflags("/PDBALTPATH:FusionFramework.pdb", { force = true })
    add_shflags("/PDBSTRIPPED:$(builddir)/FusionFramework.stripped.pdb", { force = true })
    add_installfiles(path.join(fusionui_root, "assets/fonts/*.ttf"), path.join(fusionui_root, "assets/fonts/*.otf"),
        path.join(fusionui_root, "assets/fonts/*.txt"), { prefixdir = "F4SE/Plugins/FusionUI/fonts" })
    add_installfiles(path.join(fusionui_root, "assets/translations/FusionFramework_*.txt"), { prefixdir = "F4SE/Plugins" })
    add_installfiles(path.join(fusionframework_root, "FusionFramework.toml"), { prefixdir = "F4SE/Plugins" })
    add_installfiles(path.join(fusionframework_root, "assets/stash/Fallout4.esm.json"), { prefixdir = "F4SE/Plugins/FusionFramework/Stash" })
    add_installfiles(path.join(fusionframework_root, "assets/origins/FusionFramework.esl.json"), { prefixdir = "F4SE/Plugins/FusionFramework/Origins" })
    for _, pack in ipairs({"fusion", "fo76", "fo4", "skyrim", "starfield", "fo3", "fnv", "map"}) do
        add_installfiles(path.join(fusionui_root, "assets/icons/" .. pack .. ".json"), path.join(fusionui_root, "assets/icons/" .. pack .. ".dds"),
            { prefixdir = "F4SE/Plugins/FusionUI/icons" })
    end
    add_installfiles(path.join(fusionui_root, "assets/crosshairs/builtin.json"), path.join(fusionui_root, "assets/crosshairs/shapes.json"),
        { prefixdir = "F4SE/Plugins/FusionUI/crosshairs" })
    for _, set in ipairs({"xbox", "playstation", "playstation/hud"}) do
        add_installfiles(path.join(fusionui_root, "assets/pads/" .. set .. "/*.png"), path.join(fusionui_root, "assets/pads/" .. set .. "/*.txt"),
            { prefixdir = "F4SE/Plugins/FusionUI/pads/" .. set })
    end
    after_build(function (target)
        if os.projectdir() ~= fusionframework_root then return end
        os.tryrm(path.join(fusionframework_root, "F4SE"))
        local srcfiles, dstfiles = target:installfiles(fusionframework_root)
        for i, src in ipairs(srcfiles or {}) do os.cp(src, dstfiles[i]) end
    end)
target_end()

if fusionframework_standalone then
    target("fusion-settings-backups-test")
        set_kind("binary")
        set_default(false)
        add_cxxflags("/utf-8", { force = true })
        add_includedirs(path.join(fusionframework_root, "include"), path.join(fusionui_root, "src"))
        add_files(path.join(fusionframework_root, "tests/SettingsBackups.cpp"), path.join(fusionframework_root, "src/Config.cpp"),
            path.join(fusionframework_root, "src/ConfigStore.cpp"), path.join(fusionui_root, "src/core/SettingsBackups.cpp"))
        add_packages("toml11", "spdlog")
    target_end()
end

function fusionframework_use()
    add_includedirs(path.join(fusionframework_root, "include"))
    add_files(path.join(fusionframework_root, "src/consumer/*.cpp"))
    add_packages("toml11")
    local prebuilt = os.getenv("FUSIONFRAMEWORK_LIBDIR")
    if prebuilt then
        add_deps("fusion-framework-minhook")
        add_linkdirs(prebuilt)
        add_links("FusionFramework")
    else
        add_deps("fusion-framework-minhook", "FusionFramework")
    end
    add_shflags("/DELAYLOAD:FusionFramework.dll", { force = true })
    add_syslinks("delayimp")
end

function fusionui_use()
    fusionui_dirs()
    add_rules("fusionui.version")
    add_packages("imgui", { links = {} })
    add_packages("nlohmann_json", "stb")
    add_defines("GImGui=(ImGui::GetCurrentContext())")
end

function fusionframework_use_config()
    add_includedirs(path.join(fusionframework_root, "include"))
    add_files(path.join(fusionframework_root, "src/Config.cpp"), path.join(fusionframework_root, "src/ConfigStore.cpp"))
    add_packages("toml11")
end

function fusionframework_use_denseland_core()
    add_includedirs(path.join(fusionframework_root, "src/terrain"))
    add_files(path.join(fusionframework_root, "src/terrain/DenseLandCore.cpp"))
    add_packages("libdeflate")
end

function fusionframework_use_pure()
    add_includedirs(path.join(fusionframework_root, "include"))
    add_files(path.join(fusionframework_root, "src/Config.cpp"), path.join(fusionframework_root, "src/archives/Archives.cpp"),
        path.join(fusionframework_root, "src/archives/TextureArchive.cpp"))
    add_packages("toml11", "libdeflate")
end

