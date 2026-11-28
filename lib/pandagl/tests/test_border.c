/*
 * lib/pandagl/tests/test_border.c
 *
 * Copyright (c) 2026, Liu Chao <hello@lcui.dev> All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * This file is part of LCUI, distributed under the MIT License found
 * in the LICENSE.TXT file in the root directory of this source tree.
 */

/*
 * The rounded border paints its arc band over whatever is underneath. A
 * translucent border colour must composite there, not replace the pixel:
 * replacing drops the destination's alpha and turns a 50% white border over a
 * dark background into solid white.
 */

#include <stdio.h>
#include <pandagl.h>
#include <ctest.h>

static void fill_border(pd_border_t *border, pd_color_t color, int width,
                        int radius)
{
        border->top.color = color;
        border->right.color = color;
        border->bottom.color = color;
        border->left.color = color;
        border->top.width = width;
        border->right.width = width;
        border->bottom.width = width;
        border->left.width = width;
        border->top_left_radius = radius;
        border->top_right_radius = radius;
        border->bottom_left_radius = radius;
        border->bottom_right_radius = radius;
}

static void should_composite_translucent_arc(void)
{
        pd_border_t border = { 0 };
        pd_canvas_t canvas;
        pd_context_t ctx;
        pd_rect_t box = { 10, 10, 60, 60 };
        pd_color_t edge;

        pd_canvas_init(&canvas);
        canvas.color_type = PD_COLOR_TYPE_ARGB;
        pd_canvas_create(&canvas, 100, 100);
        pd_canvas_clear(&canvas, pd_rgb(32, 32, 32));
        ctx.rect = (pd_rect_t){ 0, 0, 100, 100 };
        ctx.with_alpha = true;
        pd_canvas_quote(&ctx.canvas, &canvas, &ctx.rect);
        fill_border(&border, pd_argb(127, 255, 255, 255), 2, 10);
        pd_paint_border(&ctx, &border, &box);

        /* Roughly 45 degrees along the top-left arc. */
        edge = pd_canvas_get_pixel(&canvas, 13, 12);
        ctest_equal_int("arc coverage should keep the destination alpha",
                        edge.a, 255);
        ctest_equal_bool("arc coverage should blend with the background",
                         edge.r > 40 && edge.r < 200, true);
        pd_canvas_destroy(&canvas);
}

/* The rounded fill primitive must paint inside the arcs and leave the corners
 * untouched, so a widget background can be clipped without an alpha-clearing
 * pass on a separate layer. */
static void should_fill_inside_arcs_only(void)
{
        static const unsigned int radii[4] = { 10, 10, 10, 10 };
        pd_canvas_t canvas;
        pd_color_t center, corner, edge;

        pd_canvas_init(&canvas);
        canvas.color_type = PD_COLOR_TYPE_ARGB;
        pd_canvas_create(&canvas, 100, 100);
        pd_canvas_clear(&canvas, pd_rgb(32, 32, 32));
        pd_canvas_fill_rounded(&canvas, pd_rgb(200, 100, 50),
                               &(pd_rect_t){ 10, 10, 60, 60 }, radii);
        center = pd_canvas_get_pixel(&canvas, 40, 40);
        corner = pd_canvas_get_pixel(&canvas, 10, 10);
        ctest_equal_bool("rounded fill should paint the interior",
                         center.r == 200 && center.a == 255, true);
        ctest_equal_bool("rounded fill should leave the corner untouched",
                         corner.r == 32 && corner.a == 255, true);
        {
                int i, steps = 0;

                int j;

                for (i = 10; i < 21; ++i) {
                        for (j = 10; j < 21; ++j) {
                                edge = pd_canvas_get_pixel(&canvas, (unsigned)i,
                                                           (unsigned)j);
                                if (edge.r > 40 && edge.r < 195) {
                                        ++steps;
                                }
                        }
                }
                ctest_equal_bool("rounded fill should feather the arc edge",
                                 steps >= 3, true);
        }
        pd_canvas_destroy(&canvas);
}

/* Filling a whole canvas with the primitive must match the plain fill. */
static void should_fill_everything_with_zero_radius(void)
{
        static const unsigned int radii[4] = { 0, 0, 0, 0 };
        pd_canvas_t canvas;
        pd_color_t p;

        pd_canvas_init(&canvas);
        canvas.color_type = PD_COLOR_TYPE_ARGB;
        pd_canvas_create(&canvas, 40, 40);
        pd_canvas_clear(&canvas, pd_rgb(32, 32, 32));
        pd_canvas_fill_rounded(&canvas, pd_rgb(200, 100, 50),
                               &(pd_rect_t){ 0, 0, 40, 40 }, radii);
        p = pd_canvas_get_pixel(&canvas, 0, 0);
        ctest_equal_bool("zero radius should fill the corner",
                         p.r == 200 && p.g == 100 && p.b == 50, true);
        p = pd_canvas_get_pixel(&canvas, 39, 39);
        ctest_equal_bool("zero radius should fill the opposite corner",
                         p.r == 200, true);
        pd_canvas_destroy(&canvas);
}

/* Rounded image clipping: the texture must be composited inside the arcs and
 * leave the corners untouched. */
static void should_clip_a_canvas_to_rounded_corners(void)
{
        static const unsigned int radii[4] = { 10, 10, 10, 10 };
        pd_canvas_t dst, src;
        pd_color_t corner, center;

        pd_canvas_init(&dst);
        dst.color_type = PD_COLOR_TYPE_ARGB;
        pd_canvas_create(&dst, 100, 100);
        pd_canvas_clear(&dst, pd_rgb(32, 32, 32));
        pd_canvas_init(&src);
        src.color_type = PD_COLOR_TYPE_ARGB;
        pd_canvas_create(&src, 60, 60);
        pd_canvas_clear(&src, pd_rgb(200, 100, 50));
        pd_canvas_mix_rounded(&dst, &src, 10, 10, true,
                              &(pd_rect_t){ 10, 10, 60, 60 }, radii);
        corner = pd_canvas_get_pixel(&dst, 10, 10);
        center = pd_canvas_get_pixel(&dst, 40, 40);
        ctest_equal_bool("rounded mix should leave the corner untouched",
                         corner.r == 32, true);
        ctest_equal_bool("rounded mix should paint the interior",
                         center.r == 200 && center.a == 255, true);
        pd_canvas_destroy(&dst);
        pd_canvas_destroy(&src);
}

/* A circle is a rounded rect whose radius is half the box. The edge must be a
 * smooth ramp: several distinct intermediate colours along the diagonal, not a
 * two-step hard edge. */
static void should_feather_a_full_circle(void)
{
        static const unsigned int radii[4] = { 20, 20, 20, 20 };
        int i, steps = 0;
        pd_canvas_t canvas;
        pd_color_t p;

        pd_canvas_init(&canvas);
        canvas.color_type = PD_COLOR_TYPE_ARGB;
        pd_canvas_create(&canvas, 64, 64);
        pd_canvas_clear(&canvas, pd_rgb(255, 255, 255));
        pd_canvas_fill_rounded(&canvas, pd_rgb(220, 40, 40),
                               &(pd_rect_t){ 8, 8, 40, 40 }, radii);
        for (i = 6; i < 30; ++i) {
                p = pd_canvas_get_pixel(&canvas, (unsigned)i, (unsigned)i);
                if (p.r > 60 && p.r < 235) {
                        ++steps;
                }
        }
        ctest_equal_bool("circle edge should have a smooth colour ramp",
                         steps >= 3, true);
        pd_canvas_destroy(&canvas);
}

/* A widget with border-radius but no border width must not be touched by the
 * border pass: any pixel it writes would be an extra anti-aliased ring over the
 * background's own edge, which makes corners look hard and dirty. */
static void should_keep_canvas_with_zero_width_border(void)
{
        pd_border_t border = { 0 };
        pd_canvas_t plain, bordered;
        pd_context_t ctx = { 0 };
        int x, y, diff = 0;
        static const unsigned int radii[4] = { 16, 16, 16, 16 };

        pd_canvas_init(&plain);
        plain.color_type = PD_COLOR_TYPE_ARGB;
        pd_canvas_create(&plain, 32, 32);
        pd_canvas_clear(&plain, pd_rgb(255, 255, 255));
        pd_canvas_fill_rounded(&plain, pd_rgb(220, 40, 40),
                               &(pd_rect_t){ 0, 0, 32, 32 }, radii);

        pd_canvas_init(&bordered);
        bordered.color_type = PD_COLOR_TYPE_ARGB;
        pd_canvas_create(&bordered, 32, 32);
        pd_canvas_clear(&bordered, pd_rgb(255, 255, 255));
        pd_canvas_fill_rounded(&bordered, pd_rgb(220, 40, 40),
                               &(pd_rect_t){ 0, 0, 32, 32 }, radii);
        ctx.rect = (pd_rect_t){ 0, 0, 32, 32 };
        ctx.with_alpha = true;
        pd_canvas_quote(&ctx.canvas, &bordered, &ctx.rect);
        fill_border(&border, pd_rgb(0, 0, 0), 0, 16);
        pd_paint_border(&ctx, &border, &(pd_rect_t){ 0, 0, 32, 32 });

        for (y = 0; y < 32; ++y) {
                for (x = 0; x < 32; ++x) {
                        pd_color_t a = pd_canvas_get_pixel(&plain, (unsigned)x,
                                                           (unsigned)y);
                        pd_color_t b = pd_canvas_get_pixel(
                            &bordered, (unsigned)x, (unsigned)y);

                        if (a.value != b.value) {
                                ++diff;
                        }
                }
        }
        ctest_equal_int("zero-width border should not repaint the corner", diff,
                        0);
        pd_canvas_destroy(&plain);
        pd_canvas_destroy(&bordered);
}

void test_pandagl_border(void)
{
        ctest_describe("rounded arc compositing",
                       should_composite_translucent_arc);
        ctest_describe("rounded fill inside arcs",
                       should_fill_inside_arcs_only);
        ctest_describe("rounded fill zero radius",
                       should_fill_everything_with_zero_radius);
        ctest_describe("rounded canvas clipping",
                       should_clip_a_canvas_to_rounded_corners);
        ctest_describe("circle edge ramp", should_feather_a_full_circle);
        ctest_describe("zero-width border no-op",
                       should_keep_canvas_with_zero_width_border);
}
