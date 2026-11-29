/*
 * tests/cases/test_widget_opacity.c
 *
 * Copyright (c) 2023-2026, Liu Chao <hello@lcui.dev> All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * This file is part of LCUI, distributed under the MIT License found in the
 * LICENSE.TXT file in the root directory of this source tree.
 */

#include <stdio.h>
#include <stdlib.h>
#include <LCUI.h>
#include <ctest-custom.h>
#include "../scenes/widget_opacity_scene.h"

#define PARENT_OPACITY 0.8f
#define CHILD_OPACITY 0.5f

static widget_opacity_scene_t scene;

static int check_color(pd_color_t a, pd_color_t b)
{
        return abs(a.r - b.r) < 2 && abs(a.g - b.g) < 2 && abs(a.b - b.b) < 2;
}

static void check_widget_opactiy(void)
{
        pd_canvas_t canvas;
        pd_color_t color;
        pd_color_t tmp;
        pd_color_t expected_color;
        pd_color_t child_bgcolor = pd_rgb(0, 255, 0);
        pd_color_t child_footer_bgcolor = pd_rgb(255, 255, 255);
        pd_color_t parent_bgcolor = pd_rgb(255, 0, 0);
        pd_color_t parent_bcolor = pd_rgb(0, 0, 0);
        pd_color_t bgcolor = pd_rgb(255, 255, 255);
        pd_rect_t rect = { 0, 0, 400, 256 };
        pd_context_t paint;

        pd_canvas_init(&canvas);
        pd_canvas_create(&canvas, rect.width, rect.height);
        pd_canvas_clear(&canvas, bgcolor);

        ui_metrics.dpi = 96;

        paint.with_alpha = false;
        paint.rect.width = 400;
        paint.rect.height = 256;
        paint.rect.x = paint.rect.y = 0;
        pd_canvas_quote(&paint.canvas, &canvas, &rect);

        ui_widget_set_style_string(scene.parent, "opacity", "0.8");
        ui_widget_resize(scene.parent, 512, 256);
        ui_widget_request_refresh_style(scene.child);
        ui_widget_request_refresh_style(scene.parent);
        ui_widget_update(scene.parent);
        ui_widget_render(scene.parent, &paint);

        expected_color = bgcolor;
        color = pd_canvas_get_pixel(&canvas, 10, 10);
        pd_blend_pixel(&expected_color, &parent_bcolor,
                       (int)(PARENT_OPACITY * 255));
        ctest_equal_bool("should match parent border color",
                         check_color(expected_color, color), true);

        expected_color = bgcolor;
        color = pd_canvas_get_pixel(&canvas, 30, 30);
        pd_blend_pixel(&expected_color, &parent_bgcolor,
                       (int)(PARENT_OPACITY * 255));
        ctest_equal_bool("should match parent background color",
                         check_color(expected_color, color), true);

        tmp = parent_bgcolor;
        expected_color = bgcolor;
        color = pd_canvas_get_pixel(&canvas, 60, 90);
        pd_blend_pixel(&tmp, &child_bgcolor, (int)(CHILD_OPACITY * 255));
        pd_blend_pixel(&expected_color, &tmp, (int)(PARENT_OPACITY * 255));
        ctest_equal_bool("should match child 1 background color",
                         check_color(expected_color, color), true);

        tmp = parent_bgcolor;
        expected_color = bgcolor;
        color = pd_canvas_get_pixel(&canvas, 60, 120);
        pd_blend_pixel(&tmp, &child_footer_bgcolor, (int)(CHILD_OPACITY * 255));
        pd_blend_pixel(&expected_color, &tmp, (int)(PARENT_OPACITY * 255));
        ctest_equal_bool("should match child 1 footer background color",
                         check_color(expected_color, color), true);

        expected_color = bgcolor;
        color = pd_canvas_get_pixel(&canvas, 220, 90);
        pd_blend_pixel(&expected_color, &child_bgcolor,
                       (int)(PARENT_OPACITY * 255));
        ctest_equal_bool("should match child 2 background color",
                         check_color(expected_color, color), true);
        expected_color = child_footer_bgcolor;
        color = pd_canvas_get_pixel(&canvas, 220, 120);
        ctest_equal_bool("should match child 2 footer background color",
                         check_color(expected_color, color), true);

        pd_canvas_destroy(&canvas);
}

void test_widget_opacity(void)
{
        lcui_init();
        widget_opacity_scene_build(&scene);
        ctest_describe("widget opacity", check_widget_opactiy);
        lcui_destroy();
}
