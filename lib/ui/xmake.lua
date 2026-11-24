target("libui")
    set_version("1.0.0")
    set_kind("$(kind)")
    add_files("src/**.c")
    add_deps("yutil", "pandagl", "libcss", "libthread")
    if is_plat("windows") and is_kind("static") and has_config("render-bench-diag") then
        add_defines("LCUI_RENDER_BENCH_DIAG")
        add_includedirs("../../tests/benchmarks")
    end
    set_configdir("include/ui")
    add_configfiles("src/config.h.in")
    add_headerfiles("include/ui.h", "include/(ui/*.h)")
    if is_kind("static") then
        set_configvar("LIBUI_STATIC_BUILD", 1)
    elseif is_plat("windows") then
        add_defines("LIBUI_DLL_EXPORT")
    end
