add_rules("mode.debug", "mode.release")

add_repositories("levimc-repo https://github.com/LiteLDev/xmake-repo.git")

option("target_type")
    set_default("client")
    set_showmenu(true)
    set_values("client")
option_end()

add_requires("levilamina 26.60.14", {configs = {target_type = "client"}})
add_requires("levibuildscript")
add_requires("imgui", {configs = {shared = false, win32 = true, dx11 = true}})
add_requires("nlohmann_json")

if not has_config("vs_runtime") then
    set_runtimes("MD")
end

target("ShowTheLyrics")
    add_rules("@levibuildscript/linkrule")
    add_rules("@levibuildscript/modpacker")
    add_packages("levilamina", "imgui", "nlohmann_json")
    add_defines("LL_PLAT_C", "NOMINMAX", "UNICODE", "_AMD64_")
    add_syslinks("d3d11", "d3d12", "dxgi", "winhttp", "user32", "imm32")
    set_exceptions("none")
    add_cxflags("/EHa", "/utf-8", "/W4", "/w44265", "/w44289", "/w44296",
        "/w45263", "/w44738", "/w45204")
    add_cxflags(
        "/EHs",
        "-Wno-microsoft-cast",
        "-Wno-c++2b-extensions",
        "-Wno-microsoft-include",
        "-Wno-overloaded-virtual",
        "-Wno-ignored-qualifiers",
        "-Wno-missing-field-initializers",
        "-Wno-potentially-evaluated-expression",
        "-Wno-pragma-system-header-outside-header",
        {tools = {"clang_cl"}}
    )
    set_toolchains("clang-cl")
    set_kind("shared")
    set_languages("c++20")
    set_symbols("debug")
    add_files("windows/**.cpp")
    add_headerfiles("windows/**.h")
    add_includedirs("windows")
