#ifndef LCUI_TESTS_RENDER_BENCH_DIAG_H
#define LCUI_TESTS_RENDER_BENCH_DIAG_H

#include <stdint.h>
#include <windows.h>

typedef struct {
        uint64_t input_rects, paint_rects, paint_pixels;
        uint64_t dirty_ticks, paint_ticks;
} bench_render_diag_t;

typedef struct {
        uint64_t uploads, upload_bytes, upload_ticks, blit_ticks;
} bench_present_diag_t;

typedef enum {
        BENCH_HOT_ALLOC,
        BENCH_HOT_MIX,
        BENCH_HOT_MIX_ALPHA,
        BENCH_HOT_CROP,
        BENCH_HOT_ROTATE,
        BENCH_HOT_LAYER,
        BENCH_HOT_SELF,
        BENCH_HOT_COUNT
} bench_hot_stage_t;

enum {
        BENCH_ROTATE_PIXELS,
        BENCH_ROTATE_EMPTY,
        BENCH_ROTATE_OUTSIDE,
        BENCH_ROTATE_COUNT
};

extern volatile LONG64 bench_hot_ticks[BENCH_HOT_COUNT];
extern volatile LONG64 bench_rotate_counts[BENCH_ROTATE_COUNT];

static inline uint64_t bench_diag_now(void)
{
        LARGE_INTEGER now;

        QueryPerformanceCounter(&now);
        return (uint64_t)now.QuadPart;
}

#define BENCH_HOT_MEASURE(stage, operation)                               \
        do {                                                              \
                uint64_t hot_start = bench_diag_now();                    \
                operation;                                                \
                InterlockedAdd64(&bench_hot_ticks[stage],                 \
                                 (LONG64)(bench_diag_now() - hot_start)); \
        } while (0)

void bench_render_diag_reset(void);
bench_render_diag_t bench_render_diag_snapshot(void);
void bench_present_diag_reset(void);
bench_present_diag_t bench_present_diag_snapshot(void);

#endif
