/*
 * lib/pandagl/tests/test_canvas_mix.c
 *
 * Copyright (c) 2023-2026, Liu Chao <hello@lcui.dev> All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * This file is part of LCUI, distributed under the MIT License found
 * in the LICENSE.TXT file in the root directory of this source tree.
 */

#include <stdio.h>
#include <ctest.h>
#include <pandagl.h>

int color2str(char *str, const pd_color_t *color)
{
        return sprintf(str, "rgba(%d, %d, %d, %g)", color->r, color->g,
                       color->b, color->a / 255.f);
}

/* Frozen copy of the per-pixel source-over math in pixel.h. The canvas mix
 * may add cheaper branches, but it must keep producing these exact bytes. */
static pd_color_t expected_over(pd_color_t dst, pd_color_t src, double opacity)
{
        double src_a = src.a * opacity / 255.0;
        double a = (1.0 - src_a) * dst.a / 255.0;
        double out_a = src_a + a;

        if (out_a > 0) {
                src_a /= out_a;
                a /= out_a;
        }
        dst.r = (unsigned char)(src.r * src_a + dst.r * a);
        dst.g = (unsigned char)(src.g * src_a + dst.g * a);
        dst.b = (unsigned char)(src.b * src_a + dst.b * a);
        dst.a = (unsigned char)(255.0 * out_a);
        return dst;
}

static pd_color_t expected_blend(pd_color_t dst, pd_color_t src, double opacity)
{
        int a = (uint8_t)(src.a * opacity);

        dst.r = (unsigned char)((((int)src.r - (int)dst.r) * a >> 8) + dst.r);
        dst.g = (unsigned char)((((int)src.g - (int)dst.g) * a >> 8) + dst.g);
        dst.b = (unsigned char)((((int)src.b - (int)dst.b) * a >> 8) + dst.b);
        return dst;
}

static bool colors_equal(pd_color_t a, pd_color_t b)
{
        return a.a == b.a && a.r == b.r && a.g == b.g && a.b == b.b;
}

/* Every source/destination alpha pair must produce the same bytes as the
 * general floating-point formula, including the fully transparent and fully
 * opaque pixels that the fast paths take. */
static void check_alpha_mix_table(void)
{
        int x, y, i, p, mismatches = 0;
        static const float opacities[] = { 1.0, 0.5, 0.25, 0.0 };
        /* Rounding at the byte boundary depends on the colors too, so sweep a
         * few dense and edge-heavy pairs in addition to one gradient. */
        static const pd_color_t pairs[][2] = {
                { { .a = 0, .r = 37, .g = 91, .b = 13 },
                  { .a = 0, .r = 200, .g = 120, .b = 40 } },
                { { .a = 0, .r = 0, .g = 0, .b = 0 },
                  { .a = 0, .r = 255, .g = 255, .b = 255 } },
                { { .a = 0, .r = 255, .g = 255, .b = 255 },
                  { .a = 0, .r = 0, .g = 0, .b = 0 } },
                { { .a = 0, .r = 1, .g = 254, .b = 127 },
                  { .a = 0, .r = 128, .g = 2, .b = 253 } },
                { { .a = 0, .r = 254, .g = 1, .b = 128 },
                  { .a = 0, .r = 127, .g = 253, .b = 2 } },
                { { .a = 0, .r = 3, .g = 5, .b = 7 },
                  { .a = 0, .r = 251, .g = 249, .b = 247 } },
        };
        pd_canvas_t src, dst;

        pd_canvas_init(&src);
        pd_canvas_init(&dst);
        src.color_type = PD_COLOR_TYPE_ARGB;
        dst.color_type = PD_COLOR_TYPE_ARGB;
        pd_canvas_create(&src, 256, 256);
        pd_canvas_create(&dst, 256, 256);
        for (p = 0; p < (int)(sizeof(pairs) / sizeof(*pairs)); ++p) {
                for (i = 0; i < (int)(sizeof(opacities) / sizeof(*opacities));
                     ++i) {
                        src.opacity = opacities[i];
                        for (y = 0; y < 256; ++y) {
                                for (x = 0; x < 256; ++x) {
                                        pd_color_t s = pairs[p][0];
                                        pd_color_t d = pairs[p][1];

                                        s.a = (uint8_t)x;
                                        d.a = (uint8_t)y;
                                        *(pd_color_t *)pd_canvas_pixel_at(
                                            &src, x, y) = s;
                                        *(pd_color_t *)pd_canvas_pixel_at(
                                            &dst, x, y) = d;
                                }
                        }
                        pd_canvas_mix(&dst, &src, 0, 0, true);
                        for (y = 0; y < 256; ++y) {
                                for (x = 0; x < 256; ++x) {
                                        pd_color_t s = pairs[p][0];
                                        pd_color_t d = pairs[p][1];
                                        pd_color_t got;

                                        s.a = (uint8_t)x;
                                        d.a = (uint8_t)y;
                                        got = *(pd_color_t *)pd_canvas_pixel_at(
                                            &dst, x, y);
                                        if (!colors_equal(
                                                got, expected_over(
                                                         d, s, opacities[i]))) {
                                                ++mismatches;
                                        }
                                }
                        }
                }
        }
        ctest_equal_int("should match source-over for every alpha pair",
                        mismatches, 0);
        pd_canvas_destroy(&src);
        pd_canvas_destroy(&dst);
}

static void check_opaque_and_transparent_pixels(void)
{
        pd_canvas_t src, dst;
        pd_color_t *pixel;

        pd_canvas_init(&src);
        pd_canvas_init(&dst);
        src.color_type = PD_COLOR_TYPE_ARGB;
        dst.color_type = PD_COLOR_TYPE_ARGB;
        pd_canvas_create(&src, 1, 1);
        pd_canvas_create(&dst, 1, 1);

        *(pd_color_t *)pd_canvas_pixel_at(&src, 0, 0) =
            pd_argb(255, 10, 20, 30);
        *(pd_color_t *)pd_canvas_pixel_at(&dst, 0, 0) =
            pd_argb(77, 200, 100, 50);
        pd_canvas_mix(&dst, &src, 0, 0, true);
        pixel = (pd_color_t *)pd_canvas_pixel_at(&dst, 0, 0);
        ctest_equal_bool("should copy an opaque pixel byte for byte",
                         colors_equal(*pixel, pd_argb(255, 10, 20, 30)), true);

        *(pd_color_t *)pd_canvas_pixel_at(&src, 0, 0) = pd_argb(0, 10, 20, 30);
        *(pd_color_t *)pd_canvas_pixel_at(&dst, 0, 0) =
            pd_argb(77, 200, 100, 50);
        pd_canvas_mix(&dst, &src, 0, 0, true);
        pixel = (pd_color_t *)pd_canvas_pixel_at(&dst, 0, 0);
        ctest_equal_bool("should keep a destination that already has alpha",
                         colors_equal(*pixel, pd_argb(77, 200, 100, 50)), true);

        *(pd_color_t *)pd_canvas_pixel_at(&dst, 0, 0) =
            pd_argb(0, 200, 100, 50);
        pd_canvas_mix(&dst, &src, 0, 0, true);
        pixel = (pd_color_t *)pd_canvas_pixel_at(&dst, 0, 0);
        ctest_equal_bool("should clear color left in a transparent destination",
                         colors_equal(*pixel, pd_argb(0, 0, 0, 0)), true);

        pd_canvas_destroy(&src);
        pd_canvas_destroy(&dst);
}

/* The non-accumulating blits must keep their integer byte math. */
static void check_blend_tables(void)
{
        int x, i, mismatches = 0;
        static const float opacities[] = { 1.0, 0.5, 0.0 };
        pd_canvas_t src, dst, rgb_dst;
        uint8_t *bytes;

        pd_canvas_init(&src);
        pd_canvas_init(&dst);
        pd_canvas_init(&rgb_dst);
        src.color_type = PD_COLOR_TYPE_ARGB;
        dst.color_type = PD_COLOR_TYPE_ARGB;
        rgb_dst.color_type = PD_COLOR_TYPE_RGB888;
        pd_canvas_create(&src, 256, 1);
        pd_canvas_create(&dst, 256, 1);
        pd_canvas_create(&rgb_dst, 256, 1);
        for (i = 0; i < (int)(sizeof(opacities) / sizeof(*opacities)); ++i) {
                src.opacity = opacities[i];
                for (x = 0; x < 256; ++x) {
                        *(pd_color_t *)pd_canvas_pixel_at(&src, x, 0) =
                            pd_argb((uint8_t)x, 37, 91, 13);
                        *(pd_color_t *)pd_canvas_pixel_at(&dst, x, 0) =
                            pd_argb(200, 200, 120, 40);
                }
                pd_canvas_mix(&dst, &src, 0, 0, false);
                for (x = 0; x < 256; ++x) {
                        pd_color_t want = expected_blend(
                            pd_argb(200, 200, 120, 40),
                            pd_argb((uint8_t)x, 37, 91, 13), opacities[i]);
                        pd_color_t got = pd_canvas_get_pixel(&dst, x, 0);

                        if (!colors_equal(got, want)) {
                                ++mismatches;
                        }
                }
                pd_canvas_clear(&rgb_dst, pd_rgb(200, 120, 40));
                pd_canvas_mix(&rgb_dst, &src, 0, 0, true);
                bytes = pd_canvas_pixel_at(&rgb_dst, 0, 0);
                for (x = 0; x < 256; ++x) {
                        pd_color_t want = expected_blend(
                            pd_rgb(200, 120, 40),
                            pd_argb((uint8_t)x, 37, 91, 13), opacities[i]);

                        if (bytes[x * 3] != want.b ||
                            bytes[x * 3 + 1] != want.g ||
                            bytes[x * 3 + 2] != want.r) {
                                ++mismatches;
                        }
                }
        }
        ctest_equal_int("should match integer blending for every alpha",
                        mismatches, 0);
        pd_canvas_destroy(&src);
        pd_canvas_destroy(&dst);
        pd_canvas_destroy(&rgb_dst);
}

void test_pandagl_canvas_mix_equivalence(void)
{
        check_opaque_and_transparent_pixels();
        check_alpha_mix_table();
        check_blend_tables();
}

void test_pandagl_canvas_mix(void)
{
        char rgba_str[64];
        pd_color_t *pixel;
        pd_color_t white = pd_rgb(255, 255, 255);
        pd_color_t red = pd_rgb(255, 0, 0);
        pd_color_t blue = pd_argb(204, 0, 0, 255);
        pd_canvas_t white_layer;
        pd_canvas_t red_layer;
        pd_canvas_t blue_layer;

        pd_canvas_init(&white_layer);
        white_layer.color_type = PD_COLOR_TYPE_ARGB;
        pd_canvas_create(&white_layer, 100, 100);
        pd_canvas_clear(&white_layer, white);

        pd_canvas_init(&red_layer);
        red_layer.color_type = PD_COLOR_TYPE_ARGB;
        red_layer.opacity = 0.5;
        pd_canvas_create(&red_layer, 80, 80);
        pd_canvas_clear(&red_layer, red);

        pd_canvas_init(&blue_layer);
        blue_layer.color_type = PD_COLOR_TYPE_ARGB;
        pd_canvas_create(&blue_layer, 60, 60);
        pd_canvas_clear(&blue_layer, blue);

        pd_canvas_mix(&red_layer, &blue_layer, 10, 10, true);
        pixel = (pd_color_t *)pd_canvas_pixel_at(&red_layer, 15, 15);
        color2str(rgba_str, pixel);
        ctest_equal_str("red_layer(15, 15)", rgba_str, "rgba(50, 0, 204, 1)");

        pd_canvas_mix(&white_layer, &red_layer, 10, 10, true);
        pixel = (pd_color_t *)pd_canvas_pixel_at(&white_layer, 0, 0);
        color2str(rgba_str, pixel);
        ctest_equal_str("white_layer(0, 0)", rgba_str,
                        "rgba(255, 255, 255, 1)");

        pixel = (pd_color_t *)pd_canvas_pixel_at(&white_layer, 15, 15);
        color2str(rgba_str, pixel);
        ctest_equal_str("white_layer(15, 15)", rgba_str,
                        "rgba(255, 127, 127, 1)");

        pixel = (pd_color_t *)pd_canvas_pixel_at(&white_layer, 25, 25);
        color2str(rgba_str, pixel);
        ctest_equal_str("white_layer(25, 25)", rgba_str,
                        "rgba(152, 127, 229, 1)");

        pd_canvas_destroy(&white_layer);
        pd_canvas_destroy(&red_layer);
        pd_canvas_destroy(&blue_layer);
}
