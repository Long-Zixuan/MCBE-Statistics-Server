-- LoongLy MCBE Statistics Server (LMSS) — LeviLamina client port
-- Target: Windows x64, Minecraft Bedrock 26.60.x / LeviLamina 26.60.x client, clang-cl
add_rules("mode.debug", "mode.release")

add_repositories("levimc-repo https://github.com/LiteLDev/xmake-repo.git")

-- LMSS is an in-game overlay and therefore a client-side mod only.
option("target_type")
    set_default("client")
    set_showmenu(true)
    set_values("client")
option_end()

-- Exact version so the build is reproducible with the cached 26.60.14 SDK.
add_requires("levilamina 26.60.14", {configs = {target_type = get_config("target_type")}})
add_requires("levibuildscript")
add_requires("nlohmann_json v3.12.0")

-- Same Dear ImGui version the original overlay used. The package also supplies
-- imgui_impl_dx11 and imgui_impl_win32 (the game is D3D12, rendered through D3D11On12).
add_requires("imgui v1.92.4-docking", {configs = {dx11 = true, dx12 = true, win32 = true}})

if not has_config("vs_runtime") then
    set_runtimes("MD")
end

target("lmss")
    set_version("3.1.1")
    add_rules("@levibuildscript/linkrule")
    add_rules("@levibuildscript/modpacker", {modVersion = "3.1.1"})

    add_packages("levilamina", "nlohmann_json", "imgui")
    set_kind("shared")
    set_languages("c++20")
    set_symbols("debug")

    add_defines("NOMINMAX", "_HAS_CXX23=1")
    add_files("resources.rc", "src/**.cpp")
    add_headerfiles("src/**.h")
    add_includedirs("src")

    if is_plat("windows") then
        -- LeviLamina is built with /EHa; keep the same exception model.
        set_exceptions("none")
        add_cxflags("/EHa", "/utf-8", "/W4", "/w44265", "/w44289", "/w44296", "/w45263", "/w44738", "/w45204")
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
        set_toolchains("clang-cl")

        add_syslinks(
            "ntdll",
            "windowsapp",
            "d3d11",
            "d3d12",
            "dxgi",
            "d2d1",
            "gdi32",
            "user32",
            "imm32",
            "pdh",
            "ole32",
            "oleaut32",
            "wbemuuid",
            "d3dcompiler",
            "dwrite"
        )
    end
