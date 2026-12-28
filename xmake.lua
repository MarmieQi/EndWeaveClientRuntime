-- SPDX-FileCopyrightText: 2026 MarmieQi
-- SPDX-License-Identifier: Apache-2.0

add_rules("mode.debug", "mode.release")

add_repositories("levimc-repo https://github.com/LiteLDev/xmake-repo.git")

option("python_version")
    set_default("3.14")
    set_showmenu(true)
    set_description("Target CPython major.minor version")
option_end()

local python_version = get_config("python_version") or "3.14"
local py_tag = python_version:gsub("%.", "")

add_requires("levilamina 26.60.14", {configs = {target_type = "client"}})
add_requires("levibuildscript")
add_requires("python " .. python_version .. ".x")
add_requires("imgui v1.92.9+b-docking", {configs = {dx11 = true, dx12 = true, win32 = true}})

set_project("EndWeaveClientRuntime")
set_toolchains("clang-cl")
set_languages("c++23")
set_symbols("debug")

if not has_config("vs_runtime") then
    set_runtimes("MD")
end

add_cxflags("/utf-8")
if is_mode("release") then
    add_cxflags("/Gy")
    add_shflags("/INCREMENTAL:NO", "/OPT:REF", "/OPT:ICF")
end

option("wheel")
    set_showmenu(true)
    set_default("")
    set_description("Local EndWeave Windows wheel instead of GitHub Releases")
option_end()

target("EndWeaveClientRuntime")
    add_rules("@levibuildscript/modpacker", {modVersion = "26.60.0", modPlatform = "client"})
    add_rules("@levibuildscript/linkrule")
    set_kind("shared")
    add_defines("LL_PLAT_C", "NOMINMAX", "UNICODE", "_HAS_CXX23=1")
    set_exceptions("none")
    add_cxflags("/EHa", "/W4", "/w44265", "/w44289", "/w44296", "/w45263", "/w44738", "/w45204")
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
    add_includedirs(".", "src", "build/windows/i18n")
    before_build(function ()
        os.vrunv("python", {"src/i18n/generate.py", "build/windows/i18n/EwCatalog.inc"})
    end)
    add_files("src/i18n/Translator.cpp")
    add_files(
        "src/windows/memory_operators.cpp",
        "src/windows/entry.cpp",
        "src/windows/net/ProbeTransport.cpp",
        "src/windows/ui/OverlayRenderer.cpp",
        "src/windows/ui/EndWeaveOverlay.cpp",
        "src/bridge/PacketSession.cpp",
        "src/bridge/ProbeProtocol.cpp",
        "src/bridge/ServerProbe.cpp"
    )
    add_packages("levilamina", "imgui")
    add_syslinks("d3d11", "d3d12", "dxgi", "comdlg32", "shell32", "user32", "winhttp")

target("ew_embed")
    set_kind("shared")
    add_defines("NOMINMAX")
    add_includedirs("src")
    add_cxxflags("/EHsc")
    add_files("src/embed.cpp")
    add_packages("python")

target("_python")
    set_kind("shared")
    set_prefixname("")
    set_extension(".cp" .. py_tag .. "-win_amd64.pyd")
    add_files("src/binding.c")
    add_packages("python")

target("bundle")
    set_kind("phony")
    add_deps("EndWeaveClientRuntime", "ew_embed", "_python")
    on_build(function (target)
        if not import("core.base.option").get("dry-run") then
            import("xmake.windows", {rootdir = os.projectdir()})(target)
        end
    end)
