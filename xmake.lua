add_rules("mode.debug", "mode.release")

if is_plat("windows") then
    add_requires("minhook master")
    add_requires("libhat master")
    add_requires("safetyhook main")
    add_requires("imgui v1.92.4-docking", {configs = {dx11 = true, dx12 = true, win32 = true}})
    add_requires("nlohmann_json v3.11.3")
    set_runtimes("MD")
end

add_defines(
    "KIERO_INCLUDE_D3D11=1",
    "KIERO_INCLUDE_D3D12=1",
    "KIERO_BUILD_EXAMPLES=0"
)

target("LoongLyMCBEStatisticsServer")
    set_kind("shared")
    set_strip("all")
    set_languages("c++20")
    set_exceptions("none")
    add_headerfiles("src/(**.h)")
    add_includedirs("./src")
    add_defines("_HAS_CXX23=1")
    add_files("src/**.cpp", "resources/Resources.rc")
    add_includedirs("lib/kiero-src/include")
    add_files("lib/kiero-src/src/kiero.cpp")
    add_files("lib/kiero-src/src/hook/kiero_safetyhook.cpp")
    set_symbols("debug")
    if is_plat("windows") then
        add_packages("imgui", "nlohmann_json", "minhook", "libhat", "safetyhook")
        add_cxflags("/utf-8", "/EHa")
        add_links("ntdll", "windowsapp", "d3d11", "d3d12", "dxgi", "d2d1", "gdi32", "pdh", "ole32", "oleaut32", "wbemuuid")
    end
