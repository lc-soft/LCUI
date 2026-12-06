/*
 * lib/ui/src/ui_image_target.c
 *
 * Copyright (c) 2026, Liu Chao <hello@lcui.dev> All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * This file is part of LCUI, distributed under the MIT License found
 * in the LICENSE.TXT file in the root directory of this source tree.
 */

#include <stddef.h>

#include "ui_image_target.h"

static const int ui_image_buckets[] = {
        16, 32, 64, 128, 256, 384, 512, 768, 1024, 1536, 2048, 2560,
};

#define UI_IMAGE_BUCKET_COUNT \
        (sizeof(ui_image_buckets) / sizeof(ui_image_buckets[0]))

int ui_image_bucket_size(int target_long)
{
        size_t i;

        if (target_long <= ui_image_buckets[0]) {
                return ui_image_buckets[0];
        }
        for (i = 0; i < UI_IMAGE_BUCKET_COUNT; ++i) {
                if (target_long <= ui_image_buckets[i]) {
                        return ui_image_buckets[i];
                }
        }
        return ui_image_buckets[UI_IMAGE_BUCKET_COUNT - 1];
}

static void ui_image_bound_thumb_size(int src_w, int src_h, int *target_w,
                                      int *target_h)
{
        int long_edge = src_w > src_h ? src_w : src_h;
        float scale = 1.f;

        if (long_edge > UI_IMAGE_MAX_THUMB_LONG) {
                scale = (float)UI_IMAGE_MAX_THUMB_LONG / (float)long_edge;
        }
        *target_w = (int)((float)src_w * scale + 0.5f);
        *target_h = (int)((float)src_h * scale + 0.5f);
        if (*target_w < 1) {
                *target_w = 1;
        }
        if (*target_h < 1) {
                *target_h = 1;
        }
        if (*target_w > UI_IMAGE_MAX_THUMB_LONG) {
                *target_w = UI_IMAGE_MAX_THUMB_LONG;
        }
        if (*target_h > UI_IMAGE_MAX_THUMB_LONG) {
                *target_h = UI_IMAGE_MAX_THUMB_LONG;
        }
}

static void ui_image_natural_size(int src_w, int src_h, int *target_w,
                                  int *target_h, ui_image_variant_kind_t *kind)
{
        ui_image_bound_thumb_size(src_w, src_h, target_w, target_h);
        *kind = UI_IMAGE_VARIANT_THUMB;
}

static float ui_image_fit_scale(ui_image_fit_t fit, float width_scale,
                                float height_scale)
{
        float contain = width_scale < height_scale ? width_scale : height_scale;
        float cover = width_scale > height_scale ? width_scale : height_scale;

        switch (fit) {
        case UI_IMAGE_FIT_CONTAIN:
                return contain;
        case UI_IMAGE_FIT_COVER:
        case UI_IMAGE_FIT_FILL:
                return cover;
        case UI_IMAGE_FIT_SCALE_DOWN:
                return contain < 1.f ? contain : 1.f;
        case UI_IMAGE_FIT_NONE:
        default:
                return 1.f;
        }
}

bool ui_image_compute_target(const ui_image_request_t *req, int src_w,
                             int src_h, float ui_scale, int *target_w,
                             int *target_h, ui_image_variant_kind_t *kind)
{
        float width_scale, height_scale, scale, scaled_long;
        int src_long, target_long, short_src, long_src;

        if (!req || !target_w || !target_h || !kind) {
                return false;
        }
        if (src_w < 1 || src_h < 1 || ui_scale <= 0.f) {
                return false;
        }
        if (req->full) {
                if (src_w > UI_IMAGE_MAX_CANVAS_AXIS ||
                    src_h > UI_IMAGE_MAX_CANVAS_AXIS) {
                        return false;
                }
                if ((size_t)src_w * (size_t)src_h > UI_IMAGE_MAX_FULL_PIXELS) {
                        return false;
                }
                *target_w = src_w;
                *target_h = src_h;
                *kind = UI_IMAGE_VARIANT_FULL;
                return true;
        }
        if (req->width <= 0 || req->height <= 0) {
                ui_image_natural_size(src_w, src_h, target_w, target_h, kind);
                return true;
        }

        width_scale = (float)req->width / (float)src_w;
        height_scale = (float)req->height / (float)src_h;
        scale = ui_image_fit_scale(req->fit, width_scale, height_scale);
        src_long = src_w > src_h ? src_w : src_h;
        scaled_long = (float)src_long * scale * ui_scale;

        if (scaled_long >= (float)src_long) {
                ui_image_bound_thumb_size(src_w, src_h, target_w, target_h);
                *kind = UI_IMAGE_VARIANT_THUMB;
                return true;
        }

        target_long = (int)(scaled_long + 0.5f);
        target_long = ui_image_bucket_size(target_long);
        if (target_long >= src_long) {
                ui_image_bound_thumb_size(src_w, src_h, target_w, target_h);
                *kind = UI_IMAGE_VARIANT_THUMB;
                return true;
        }

        long_src = src_long;
        short_src = src_w > src_h ? src_h : src_w;
        *target_w = target_long;
        /* Truncate the short edge so a 64px bucket of a 91x69 source gives
         * 64x48, matching the thumbnail contract used by the integration
         * tests. Rounding up would produce 64x49. */
        *target_h = target_long * short_src / long_src;
        if (*target_h < 1) {
                *target_h = 1;
        }
        if (src_w <= src_h) {
                int tmp = *target_w;
                *target_w = *target_h;
                *target_h = tmp;
        }
        *kind = UI_IMAGE_VARIANT_THUMB;
        return true;
}
