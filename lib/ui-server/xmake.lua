add_requires("libomp", {optional = true})

option("with-openmp", {showmenu = true, default = true})

target("libui-server")
    set_version("1.0.0")
    set_kind("$(kind)")
    add_files("src/**.c")
    add_packages("libomp")
    add_options("with-openmp")
    if is_plat("windows") and is_kind("static") and has_config("render-bench-diag") then
        add_defines("LCUI_RENDER_BENCH_DIAG")
        add_includedirs("../../tests/benchmarks")
    end
    add_deps("yutil", "pandagl", "libptk", "libcss", "libui")
    set_configdir("include/ui_server")
    add_configfiles("src/config.h.in")
    add_headerfiles("include/ui_server.h", "include/ui_cursor.h",
                    "include/(ui_server/*.h)")
    if is_kind("static") then
        set_configvar("LIBUI_SERVER_STATIC_BUILD", 1)
    elseif is_plat("windows") then
        add_defines("LIBUI_SERVER_DLL_EXPORT")
    end
    if has_package("libomp") and has_config("with-openmp") then
        set_configvar("LIBUI_SERVER_HAS_OPENMP", 1)
    end
