target("render-bench")
    set_default(false)
    set_kind("binary")
    add_files("render_bench.c", "render_bench_offscreen.c", "render_bench_scene.c")
    add_deps("libui")
    if is_plat("windows") then
        add_files("render_bench_win32.c", "../scenes/spinner_perf_scene.c")
        add_deps("lcui")
        add_syslinks("comctl32")
        if get_config("kind") == "static" and has_config("render-bench-diag") then
            add_defines("LCUI_RENDER_BENCH_DIAG")
        end
    end
    add_defines('BENCH_BUILD="' .. (get_config("mode") or "unknown") .. '"')
