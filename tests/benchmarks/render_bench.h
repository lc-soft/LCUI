#ifndef LCUI_TESTS_RENDER_BENCH_H
#define LCUI_TESTS_RENDER_BENCH_H

#include <stdint.h>
#include <ui.h>
#ifdef LCUI_RENDER_BENCH_DIAG
#include "render_bench_diag.h"
#endif

#define BENCH_TILE_COLS 12
#define BENCH_TILE_ROWS 12

typedef enum {
        BENCH_SOLID,
        BENCH_TEXT,
        BENCH_ROUNDED,
        BENCH_OPACITY,
        BENCH_SPINNER
} bench_scene_kind_t;

typedef enum {
        BENCH_NONE,
        BENCH_SMALL,
        BENCH_FRAGMENTED,
        BENCH_FULL
} bench_damage_t;

typedef enum {
        BENCH_ADVANCE,
        BENCH_UPDATE,
        BENCH_CLEAR,
        BENCH_RASTER,
        BENCH_UI_SERVER,
        BENCH_PRESENT,
        BENCH_TOTAL,
        BENCH_STAGE_COUNT
} bench_stage_t;

typedef struct {
        bool window;
        bool damage_set;
        bench_scene_kind_t scene;
        bench_damage_t damage;
        size_t warmup, frames;
        int pixel_width, pixel_height;
} bench_options_t;

typedef struct {
        uint64_t ns[BENCH_STAGE_COUNT];
        size_t widgets;
} bench_frame_t;

typedef struct {
        ui_widget_t *root;
        ui_widget_t *tiles[4];
        ui_widget_t *grid[BENCH_TILE_COLS * BENCH_TILE_ROWS];
        bench_scene_kind_t kind;
        int width, height;
} bench_scene_t;

typedef struct {
        bench_frame_t *frames;
        int logical_width, logical_height, pixel_width, pixel_height;
        unsigned dpi;
        double indicator_fps;
        size_t indicator_updates;
        unsigned quadrant_tiles[4], quadrant_large[4], damage_quadrants[4];
#ifdef LCUI_RENDER_BENCH_DIAG
        bench_render_diag_t render_diag;
        bench_present_diag_t present_diag;
        uint64_t hot_ticks[BENCH_HOT_COUNT];
        uint64_t rotate_counts[BENCH_ROTATE_COUNT];
#endif
} bench_result_t;

uint64_t bench_now_ns(void);
int bench_scene_build(bench_scene_t *scene, bench_scene_kind_t kind);
bool bench_scene_check(const bench_scene_t *scene, const pd_canvas_t *canvas);
int bench_run_offscreen(const bench_options_t *opt, bench_result_t *result);
#ifdef _WIN32
int bench_run_window(const bench_options_t *opt, bench_result_t *result);
bool bench_scene_invalidate(bench_scene_t *scene, bench_damage_t damage);
void bench_scene_spread(bench_scene_t *scene, float width, float height);
#endif

#endif
