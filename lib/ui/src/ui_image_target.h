#ifndef LIB_UI_SRC_UI_IMAGE_TARGET_H
#define LIB_UI_SRC_UI_IMAGE_TARGET_H

#include <ui/image.h>

/** Long edge cap for thumbnails / natural-size decodes. */
#define UI_IMAGE_MAX_THUMB_LONG 2560

/** Pixel budget for full-size (non-bucketed) decodes: 100 MP. */
#define UI_IMAGE_MAX_FULL_PIXELS (100 * 1024 * 1024)

/** pd_canvas_create() aborts above this axis length. */
#define UI_IMAGE_MAX_CANVAS_AXIS 100000

int ui_image_bucket_size(int target_long);

bool ui_image_compute_target(const ui_image_request_t *req, int src_w,
                             int src_h, float ui_scale, int *target_w,
                             int *target_h, ui_image_variant_kind_t *kind);

#endif
