#include <pandagl.h>
#include <ui/metrics.h>
#include "render_bench.h"

static void render_frame(ui_widget_t *root, pd_context_t *paint,
                         bench_frame_t *frame)
{
        uint64_t start, updated, cleared, end;

        start = bench_now_ns();
        ui_update();
        updated = bench_now_ns();
        pd_canvas_clear(&paint->canvas, pd_argb(0, 0, 0, 0));
        cleared = bench_now_ns();
        frame->widgets = ui_widget_render(root, paint);
        end = bench_now_ns();
        frame->ns[BENCH_UPDATE] = updated - start;
        frame->ns[BENCH_CLEAR] = cleared - updated;
        frame->ns[BENCH_RASTER] = end - cleared;
        frame->ns[BENCH_TOTAL] = end - start;
}

int bench_run_offscreen(const bench_options_t *opt, bench_result_t *result)
{
        size_t i;
        int status = 1;
        bench_scene_t scene;
        bench_frame_t warmup;
        pd_context_t paint;

        ui_init();
        pd_canvas_init(&paint.canvas);
        if (bench_scene_build(&scene, opt->scene)) {
                goto done;
        }
        result->logical_width = scene.width;
        result->logical_height = scene.height;
        result->pixel_width = ui_compute((float)scene.width);
        result->pixel_height = ui_compute((float)scene.height);
        result->dpi = (unsigned)ui_metrics.dpi;
        paint.rect =
            (pd_rect_t){ 0, 0, result->pixel_width, result->pixel_height };
        paint.with_alpha = true;
        paint.canvas.color_type = PD_COLOR_TYPE_ARGB;
        if (pd_canvas_create(&paint.canvas, paint.rect.width,
                             paint.rect.height)) {
                goto done;
        }
        ui_update();
        for (i = 0; i < opt->warmup; ++i) {
                render_frame(scene.root, &paint, &warmup);
        }
        for (i = 0; i < opt->frames; ++i) {
                render_frame(scene.root, &paint, &result->frames[i]);
        }
        status = !result->frames[opt->frames - 1].widgets ||
                 !bench_scene_check(&scene, &paint.canvas);
done:
        pd_canvas_destroy(&paint.canvas);
        ui_destroy();
        return status;
}
