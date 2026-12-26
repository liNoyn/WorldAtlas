add_rules("mode.debug", "mode.release")

-- Build one side at a time:
--   xmake f -m release --target_type=server && xmake build WorldAtlasServer
--   xmake f -m release --target_type=client && xmake build WorldAtlas
--   xmake build AtlasCoreTests && xmake run AtlasCoreTests   (either side)
option("target_type")
    set_default("client")
    set_showmenu(true)
    set_values("server", "client")
option_end()

add_repositories("levimc-repo https://github.com/LiteLDev/xmake-repo.git")

local is_server = (get_config("target_type") or "client") == "server"
-- LeviLamina versions the two sides are built and checked with.
local ll_version = is_server and "26.60.0" or "26.60.8"
add_requires("levilamina " .. ll_version, {configs = {target_type = is_server and "server" or "client"}})
add_requires("levibuildscript 0.6.1")
add_requires("zlib v1.3.2")
add_requires("nlohmann_json")
if not is_server then
    add_requires("imgui v1.91.9", {configs = {shared = false, win32 = true, dx11 = true, no_demo_windows = true}})
    add_requires("minhook v1.3.4", {configs = {shared = false}})
    add_requires("stb 2025.03.14")
end

if not has_config("vs_runtime") then
    set_runtimes("MD")
end

-- LeviLamina 26.60 headers need the clang frontend.
set_toolchains("clang-cl")

local mod_version = "0.4.0"

local function mod_flags()
    -- Keep the build folder's path out of the DLL.
    add_shflags("/PDBALTPATH:%_PDB%", {force = true})
    add_cxflags("/utf-8", "/W4", "/w44265", "/w44289", "/w44296", "/w45263", "/w44738", "/w45204")
    add_cxflags(
        "/EHs",
        "-Wno-microsoft-cast",
        "-Wno-invalid-offsetof",
        "-Wno-c++2b-extensions",
        "-Wno-microsoft-include",
        "-Wno-overloaded-virtual",
        "-Wno-ignored-qualifiers",
        "-Wno-missing-field-initializers",
        "-Wno-potentially-evaluated-expression",
        "-Wno-pragma-system-header-outside-header",
        {tools = {"clang_cl"}}
    )
    add_defines("NOMINMAX", "UNICODE")
end

-- Engine-free core shared by both sides and the tests.
target("AtlasCore")
    set_kind("static")
    set_languages("c++20")
    add_cxflags("/utf-8", "/W4")
    add_includedirs("common", {public = true})
    add_files("common/atlas/*.cpp")
    add_packages("zlib", {public = true})

target("AtlasCoreTests")
    set_kind("binary")
    set_languages("c++20")
    set_default(false)
    add_cxflags("/utf-8", "/W4")
    add_deps("AtlasCore")
    add_files("tests/core/*.cpp")
    add_packages("zlib")

if is_server then

target("WorldAtlasServer")
    set_kind("shared")
    set_languages("c++20")
    set_symbols("debug")
    add_rules("@levibuildscript/linkrule")
    add_rules("@levibuildscript/modpacker", {modVersion = mod_version})
    mod_flags()
    add_deps("AtlasCore")
    add_packages("levilamina", "zlib", "nlohmann_json")
    add_includedirs("server", "wire")
    add_files("server/**.cpp")
    after_build(function (target)
        local outputdir = path.join(os.projectdir(), "bin", target:name())
        io.writefile(path.join(outputdir, "manifest.json"), [[{
  "name": "WorldAtlasServer",
  "entry": "WorldAtlasServer.dll",
  "version": "]] .. mod_version .. [[",
  "type": "native",
  "platform": "server",
  "author": "Noyn",
  "description": "WorldAtlas server: renders the whole world into map regions and shares them and player positions with WorldAtlas clients."
}]])
    end)

else

target("WorldAtlas")
    set_kind("shared")
    set_languages("c++20")
    set_symbols("debug")
    add_rules("@levibuildscript/linkrule")
    add_rules("@levibuildscript/modpacker", {modVersion = mod_version})
    mod_flags()
    add_deps("AtlasCore")
    add_packages("levilamina", "zlib", "nlohmann_json", "imgui", "minhook", "stb")
    add_syslinks("user32", "d3d11", "d3d12", "dxgi", "ole32", "windowscodecs")
    add_includedirs("client", "wire", "third_party")
    add_defines('WORLDATLAS_VERSION="' .. mod_version .. '"')
    add_files("client/**.cpp")
    after_build(function (target)
        -- the icon ModMenu shows in its list
        local outdir = path.join(os.projectdir(), "bin", target:name())
        os.mkdir(outdir)
        os.cp(path.join(os.projectdir(), "assets", "icon.png"), outdir)
    end)

end

target("AtlasRegionDump")
    set_kind("binary")
    set_languages("c++20")
    set_default(false)
    add_cxflags("/utf-8", "/W4")
    add_deps("AtlasCore")
    add_files("tools/RegionDump.cpp")
    add_packages("zlib")

target("AtlasFuzz")
    set_kind("binary")
    set_languages("c++20")
    set_default(false)
    add_cxflags("/utf-8", "/W4")
    add_deps("AtlasCore")
    add_files("tests/fuzz/*.cpp")
    add_packages("zlib")
