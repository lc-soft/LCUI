/*
 * tests/integration/test_widget_paint_layer.c
 *
 * Copyright (c) 2026, Liu Chao <hello@lcui.dev> All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * This file is part of LCUI, distributed under the MIT License found
 * in the LICENSE.TXT file in the root directory of this source tree.
 */

/*
 * Widgets whose own fills are translucent must composite through their own
 * layer. The background and border engines fill pixels by replacement, so
 * drawing them straight onto existing content would write the translucent
 * colour as if it were opaque.
 */

#include <LCUI.h>
#include <stdio.h>
#include <ctest-custom.h>

static pd_canvas_t canvas;

static void reset_canvas(int width, int height, pd_color_t background)
{
        pd_canvas_destroy(&canvas);
        pd_canvas_init(&canvas);
        canvas.color_type = PD_COLOR_TYPE_ARGB;
        pd_canvas_create(&canvas, (unsigned)width, (unsigned)height);
        pd_canvas_clear(&canvas, background);
}

static void render_root(void)
{
        pd_context_t paint;
        pd_rect_t rect = { 0, 0, (int)canvas.width, (int)canvas.height };

        pd_canvas_init(&paint.canvas);
        paint.rect = rect;
        paint.with_alpha = true;
        pd_canvas_quote(&paint.canvas, &canvas, &rect);
        ui_widget_render(ui_root(), &paint);
}

static pd_color_t pixel_at(int x, int y)
{
        return pd_canvas_get_pixel(&canvas, (unsigned)x, (unsigned)y);
}

/* Half-transparent black over white must stay a mid grey. The layerless path
 * would write the raw (0, 0, 0) instead. */
static void test_translucent_background_blends(void)
{
        ui_widget_t *box = ui_create_widget(NULL);

        ui_widget_resize(ui_root(), 100, 100);
        ui_widget_set_style_string(ui_root(), "background-color", "#ffffff");
        ui_widget_set_style_string(box, "position", "absolute");
        ui_widget_set_style_string(box, "background-color",
                                   "rgba(0, 0, 0, 0.5)");
        ui_widget_resize(box, 40, 40);
        ui_widget_move(box, 10, 10);
        ui_widget_append(ui_root(), box);
        ui_update();

        reset_canvas(100, 100, pd_argb(0, 255, 255, 255));
        render_root();
        {
                pd_color_t p = pixel_at(20, 20);

                ctest_equal_bool("should blend a translucent background bar",
                                 p.r > 100 && p.r < 160, true);
        }
        ui_widget_destroy(box);
}

/* A translucent border colour blends over the widget's own background
 * instead of replacing it with the raw colour. */
static void test_translucent_border_blends(void)
{
        ui_widget_t *box = ui_create_widget(NULL);

        ui_widget_resize(ui_root(), 100, 100);
        ui_widget_set_style_string(ui_root(), "background-color",
                                   "transparent");
        ui_widget_set_style_string(box, "position", "absolute");
        ui_widget_set_style_string(box, "background-color", "#202020");
        ui_widget_set_style_string(box, "border-style", "solid");
        ui_widget_set_style_string(box, "border-width", "2px");
        ui_widget_set_style_string(box, "border-color",
                                   "rgba(255, 255, 255, 0.5)");
        ui_widget_resize(box, 60, 60);
        ui_widget_move(box, 10, 10);
        ui_widget_append(ui_root(), box);
        ui_update();

        reset_canvas(100, 100, pd_rgb(17, 17, 17));
        render_root();
        {
                pd_color_t edge = pixel_at(20, 11);
                pd_color_t inner = pixel_at(30, 30);

                ctest_equal_bool("should blend a translucent border colour",
                                 edge.r > 100 && edge.r < 200, true);
                ctest_equal_bool("should keep the opaque background",
                                 inner.r == 32, true);
        }
        ui_widget_destroy(box);
}

/* The rounded border draws its arcs over the widget background inside the
 * layer. It must composite there, not replace the pixel, or the border loses
 * the background's alpha and the edge turns into a translucent colour. */
static void test_rounded_border_composites_over_background(void)
{
        ui_widget_t *box = ui_create_widget(NULL);

        ui_widget_resize(ui_root(), 100, 100);
        ui_widget_set_style_string(ui_root(), "background-color", "#ffffff");
        ui_widget_set_style_string(box, "position", "absolute");
        ui_widget_set_style_string(box, "background-color", "#202020");
        ui_widget_set_style_string(box, "border-style", "solid");
        ui_widget_set_style_string(box, "border-width", "2px");
        ui_widget_set_style_string(box, "border-color",
                                   "rgba(255, 255, 255, 0.5)");
        ui_widget_set_style_string(box, "border-radius", "10px");
        ui_widget_resize(box, 60, 60);
        ui_widget_move(box, 10, 10);
        ui_widget_append(ui_root(), box);
        ui_update();

        reset_canvas(100, 100, pd_rgb(255, 255, 255));
        render_root();
        {
                pd_color_t edge = pixel_at(20, 11);

                ctest_equal_bool(
                    "rounded border should keep the background alpha",
                    edge.a == 255, true);
                ctest_equal_bool(
                    "rounded border should blend with the background",
                    edge.r > 100 && edge.r < 200, true);
        }
        ui_widget_destroy(box);
}

void test_widget_paint_layer(void)
{
        lcui_init();
        test_translucent_background_blends();
        test_translucent_border_blends();
        test_rounded_border_composites_over_background();
        pd_canvas_destroy(&canvas);
        lcui_destroy();
}
