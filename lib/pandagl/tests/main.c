/*
 * lib/pandagl/tests/main.c
 *
 * Copyright (c) 2026, Liu Chao <i@lc-soft.io> All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * This file is part of LCUI, distributed under the MIT License found
 * in the LICENSE.TXT file in the root directory of this source tree.
 */

#include <ctest.h>

extern void test_pandagl_canvas_mix(void);
extern void test_pandagl_border(void);
extern void test_pandagl_canvas_mix_equivalence(void);
extern void test_pandagl_image_reader(void);
extern void test_pandagl_image_memory_reader(void);
extern void test_pandagl_image_target_size(void);
extern void test_pandagl_image_max_pixels(void);
extern void test_pandagl_image_large_header_target(void);
extern void test_pandagl_font_load(void);
extern void test_pandagl_text_edit(void);
extern void test_pandagl_font_cache(void);
extern void test_pandagl_text_baseline(void);
extern void test_pandagl_text_style_tag(void);
extern void test_pandagl_canvas_rotate(void);
extern void test_pandagl_mask_composite(void);
extern void test_pandagl_text_decoration(void);

static const ctest_suite_t suites[] = {
        { "pandagl/canvas rotate", test_pandagl_canvas_rotate },
        { "pandagl/canvas mask", test_pandagl_mask_composite },
        { "pandagl/border", test_pandagl_border },
        { "pandagl/canvas mix", test_pandagl_canvas_mix },
        { "pandagl/canvas mix equivalence",
          test_pandagl_canvas_mix_equivalence },
        { "pandagl/image reader", test_pandagl_image_reader },
        { "pandagl/image memory reader", test_pandagl_image_memory_reader },
        { "pandagl/image target size", test_pandagl_image_target_size },
        { "pandagl/image max pixels", test_pandagl_image_max_pixels },
        { "pandagl/image large header target",
          test_pandagl_image_large_header_target },
        { "pandagl/font load", test_pandagl_font_load },
        { "pandagl/text edit", test_pandagl_text_edit },
        { "pandagl/font cache", test_pandagl_font_cache },
        { "pandagl/text baseline", test_pandagl_text_baseline },
        { "pandagl/text style tag", test_pandagl_text_style_tag },
        { "pandagl/text decoration", test_pandagl_text_decoration },
        { NULL, NULL }
};

CTEST_MAIN(suites)
