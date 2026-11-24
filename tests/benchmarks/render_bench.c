#include <stdio.h>
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif
#include <yutil.h>
#include "render_bench.h"

static const char *const scene_names[] = { "solid", "text", "rounded",
                                           "opacity", "spinner" };
static const char *const stage_names[] = { "advance", "update",    "clear",
                                           "raster",  "ui_server", "present",
                                           "total" };
static const char *const damage_names[] = { "none", "small", "fragmented",
                                            "full" };

#ifdef _WIN32
static LARGE_INTEGER clock_frequency;
#endif

uint64_t bench_now_ns(void)
{
#ifdef _WIN32
        LARGE_INTEGER now;

        QueryPerformanceCounter(&now);
        return (uint64_t)(now.QuadPart * (1e9 / clock_frequency.QuadPart));
#else
        struct timespec now;

        clock_gettime(CLOCK_MONOTONIC, &now);
        return (uint64_t)now.tv_sec * UINT64_C(1000000000) + now.tv_nsec;
#endif
}

static bool parse_number(const char *text, const char *end, size_t min,
                         size_t max, size_t *value)
{
        size_t count = 0;

        if (text == end) {
                return false;
        }
        for (; text != end; ++text) {
                if (*text < '0' || *text > '9' || count > max / 10) {
                        return false;
                }
                count = count * 10 + *text - '0';
        }
        if (count < min || count > max) {
                return false;
        }
        *value = count;
        return true;
}

static bool parse_size(bench_options_t *opt, const char *text)
{
        size_t width, height;
        const char *separator = strchr(text, 'x');

        if (!separator || !parse_number(text, separator, 320, 7680, &width) ||
            !parse_number(separator + 1, text + strlen(text), 240, 4320,
                          &height)) {
                return false;
        }
        opt->pixel_width = (int)width;
        opt->pixel_height = (int)height;
        return true;
}

static bool parse_option(bench_options_t *opt, const char *arg)
{
        size_t i;

        if (strcmp(arg, "--mode=offscreen") == 0) {
                opt->window = false;
                return true;
        }
        if (strcmp(arg, "--mode=window") == 0) {
                opt->window = true;
                return true;
        }
        if (strncmp(arg, "--size=", 7) == 0) {
                return parse_size(opt, arg + 7);
        }
        if (strncmp(arg, "--damage=", 9) == 0) {
                for (i = 0; i < sizeof(damage_names) / sizeof(*damage_names);
                     ++i) {
                        if (strcmp(arg + 9, damage_names[i]) == 0) {
                                opt->damage = (bench_damage_t)i;
                                opt->damage_set = true;
                                return true;
                        }
                }
                return false;
        }
        if (strncmp(arg, "--scene=", 8) == 0) {
                for (i = 0; i < sizeof(scene_names) / sizeof(*scene_names);
                     ++i) {
                        if (strcmp(arg + 8, scene_names[i]) == 0) {
                                opt->scene = (bench_scene_kind_t)i;
                                return true;
                        }
                }
                return false;
        }
        if (strncmp(arg, "--warmup=", 9) == 0) {
                return parse_number(arg + 9, arg + strlen(arg), 0, 100000,
                                    &opt->warmup);
        }
        if (strncmp(arg, "--frames=", 9) == 0) {
                return parse_number(arg + 9, arg + strlen(arg), 1, 100000,
                                    &opt->frames);
        }
        return false;
}

static int compare_samples(const void *a, const void *b)
{
        uint64_t x = *(const uint64_t *)a;
        uint64_t y = *(const uint64_t *)b;

        return (x > y) - (x < y);
}

static void print_stage(const bench_result_t *result, size_t count,
                        bench_stage_t stage, uint64_t *samples)
{
        size_t i;

        for (i = 0; i < count; ++i) {
                samples[i] = result->frames[i].ns[stage];
        }
        qsort(samples, count, sizeof(*samples), compare_samples);
        printf("%s p50_ms=%.6f p95_ms=%.6f\n", stage_names[stage],
               samples[(50 * count + 99) / 100 - 1] / 1e6,
               samples[(95 * count + 99) / 100 - 1] / 1e6);
}

#ifdef LCUI_RENDER_BENCH_DIAG
static void print_diagnostic(const bench_result_t *result, size_t count)
{
        const bench_render_diag_t *render = &result->render_diag;
        const bench_present_diag_t *present = &result->present_diag;
        double ms_per_tick = 1000.0 / clock_frequency.QuadPart / count;

        printf("diagnostic input_rects=%" PRIu64 " paint_rects=%" PRIu64
               " paint_pixels=%" PRIu64 " uploads=%" PRIu64
               " upload_bytes=%" PRIu64 "\n",
               render->input_rects, render->paint_rects, render->paint_pixels,
               present->uploads, present->upload_bytes);
        printf(
            "diagnostic_mean_ms dirty=%.6f paint=%.6f upload=%.6f blit=%.6f\n",
            render->dirty_ticks * ms_per_tick,
            render->paint_ticks * ms_per_tick,
            present->upload_ticks * ms_per_tick,
            present->blit_ticks * ms_per_tick);
        printf("hotspot_mean_ms canvas_create_copy=%.6f mix=%.6f "
               "alpha_mix=%.6f crop=%.6f "
               "spinner_rotate=%.6f spinner_present=%.6f self_paint=%.6f\n",
               result->hot_ticks[BENCH_HOT_ALLOC] * ms_per_tick,
               (result->hot_ticks[BENCH_HOT_MIX] +
                result->hot_ticks[BENCH_HOT_MIX_ALPHA]) *
                   ms_per_tick,
               result->hot_ticks[BENCH_HOT_MIX_ALPHA] * ms_per_tick,
               result->hot_ticks[BENCH_HOT_CROP] * ms_per_tick,
               result->hot_ticks[BENCH_HOT_ROTATE] * ms_per_tick,
               result->hot_ticks[BENCH_HOT_LAYER] * ms_per_tick,
               result->hot_ticks[BENCH_HOT_SELF] * ms_per_tick);
        printf("rotate_pixels=%" PRIu64 " empty=%" PRIu64 " outside=%" PRIu64
               "\n",
               result->rotate_counts[BENCH_ROTATE_PIXELS],
               result->rotate_counts[BENCH_ROTATE_EMPTY],
               result->rotate_counts[BENCH_ROTATE_OUTSIDE]);
}
#endif

static int print_result(const bench_options_t *opt,
                        const bench_result_t *result)
{
        size_t i, widgets = 0;
        uint64_t *samples = malloc(opt->frames * sizeof(*samples));

        if (!samples) {
                return 1;
        }
        for (i = 0; i < opt->frames; ++i) {
                widgets += result->frames[i].widgets;
        }
        printf("mode=%s scene=%s damage=%s build=%s logical=%dx%d pixels=%dx%d "
               "dpi=%u warmup=%zu samples=%zu widgets=%zu\n",
               opt->window ? "window" : "offscreen", scene_names[opt->scene],
               !opt->window || opt->scene == BENCH_SPINNER
                   ? "natural"
                   : damage_names[opt->damage],
               BENCH_BUILD, result->logical_width, result->logical_height,
               result->pixel_width, result->pixel_height, result->dpi,
               opt->warmup, opt->frames, widgets);
        if (opt->pixel_width) {
                const unsigned *tiles = result->quadrant_tiles;
                const unsigned *large = result->quadrant_large;
                const unsigned *damage = result->damage_quadrants;

                printf("layout quadrant_tiles=%u,%u,%u,%u", tiles[0], tiles[1],
                       tiles[2], tiles[3]);
                if (opt->scene == BENCH_SPINNER) {
                        printf(" large=%u,%u,%u,%u", large[0], large[1],
                               large[2], large[3]);
                } else if (opt->damage == BENCH_FRAGMENTED) {
                        printf(" damage_quadrants=%u,%u,%u,%u", damage[0],
                               damage[1], damage[2], damage[3]);
                }
                putchar('\n');
        }
        if (opt->scene == BENCH_SPINNER) {
                printf("indicator fps=%.3f updates=%zu\n",
                       result->indicator_fps, result->indicator_updates);
                print_stage(result, opt->frames, BENCH_ADVANCE, samples);
        }
        print_stage(result, opt->frames, BENCH_UPDATE, samples);
        if (opt->window) {
                print_stage(result, opt->frames, BENCH_UI_SERVER, samples);
                print_stage(result, opt->frames, BENCH_PRESENT, samples);
        } else {
                print_stage(result, opt->frames, BENCH_CLEAR, samples);
                print_stage(result, opt->frames, BENCH_RASTER, samples);
        }
        print_stage(result, opt->frames, BENCH_TOTAL, samples);
#ifdef LCUI_RENDER_BENCH_DIAG
        if (opt->window) {
                print_diagnostic(result, opt->frames);
        }
#endif
        free(samples);
        return 0;
}

int main(int argc, char **argv)
{
        int i, status;
        bench_options_t opt = { .damage = BENCH_FULL,
                                .warmup = 30,
                                .frames = 120 };
        bench_result_t result = { 0 };

        if (argc == 2 && strcmp(argv[1], "--help") == 0) {
                puts("render-bench [--mode=offscreen|window] "
                     "[--scene=solid|text|rounded|opacity|spinner] "
                     "[--damage=none|small|fragmented|full] [--warmup=N] "
                     "[--frames=N] [--size=WIDTHxHEIGHT]\n"
                     "Window mode requires Windows; only static window scenes "
                     "accept --damage. --size fixes the window client area "
                     "in physical pixels.");
                return 0;
        }
        for (i = 1; i < argc; ++i) {
                if (!parse_option(&opt, argv[i])) {
                        fprintf(stderr, "render-bench: invalid option: %s\n",
                                argv[i]);
                        return 1;
                }
        }
        if ((!opt.window && (opt.scene == BENCH_SPINNER || opt.pixel_width)) ||
            (opt.damage_set && (!opt.window || opt.scene == BENCH_SPINNER))) {
                fputs("render-bench: incompatible mode, scene, size or damage "
                      "option\n",
                      stderr);
                return 1;
        }
#ifndef _WIN32
        if (opt.window) {
                fputs("render-bench: window mode requires Windows\n", stderr);
                return 1;
        }
#endif
#ifdef _WIN32
        if (!QueryPerformanceFrequency(&clock_frequency)) {
                fputs("render-bench: monotonic clock unavailable\n", stderr);
                return 1;
        }
#endif
        result.frames = calloc(opt.frames, sizeof(*result.frames));
        if (!result.frames) {
                fputs("render-bench: cannot allocate samples\n", stderr);
                return 1;
        }
        logger_set_level(LOGGER_LEVEL_WARNING);
#ifdef _WIN32
        status = opt.window ? bench_run_window(&opt, &result)
                            : bench_run_offscreen(&opt, &result);
#else
        status = bench_run_offscreen(&opt, &result);
#endif
        if (!status) {
                status = print_result(&opt, &result);
        }
        if (status) {
                fputs("render-bench: run or frame validation failed\n", stderr);
        }
        free(result.frames);
        return status;
}
