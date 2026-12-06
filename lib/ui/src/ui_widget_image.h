/*
 * lib/ui/src/ui_widget_image.h
 *
 * Copyright (c) 2026, Liu Chao <hello@lcui.dev> All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * This file is part of LCUI, distributed under the MIT License found
 * in the LICENSE.TXT file in the root directory of this source tree.
 */

#ifndef LIB_UI_SRC_UI_WIDGET_IMAGE_H
#define LIB_UI_SRC_UI_WIDGET_IMAGE_H

#include <ui/types.h>
#include <ui/image.h>
#include <yutil.h>

typedef enum ui_widget_image_state {
        UI_WIDGET_IMAGE_NONE,
        UI_WIDGET_IMAGE_PENDING,
        UI_WIDGET_IMAGE_READY,
        UI_WIDGET_IMAGE_ERROR,
} ui_widget_image_state_t;

/**
 * Deferred background-image request owned by a widget.
 *
 * The URL and target box are recorded during style/layout; the actual
 * ui_image_request() happens in ui_widget_image_update_visibility() so that
 * offscreen widgets never open files or decode bitmaps.
 */
typedef struct ui_widget_image {
        ui_widget_t *widget;
        char *path;
        ui_image_request_t req;
        ui_image_loading_t loading;
        ui_widget_image_state_t state;
        ui_image_t *resource;
        int target_width;
        int target_height;
        ui_image_variant_kind_t target_kind;
        bool has_target;
        bool visible;
        bool dirty;
        bool preview;
        bool pinned;
        bool explicit_size;
        ui_image_request_t explicit_req;
        list_node_t node;
} ui_widget_image_t;

typedef ui_widget_image_t ui_widget_image_request_t;

ui_widget_image_t *ui_widget_get_image_request(ui_widget_t *w);

/** Record a new background-image URL, releasing any previous variant. */
void ui_widget_image_set_url(ui_widget_t *w, const char *path);
void ui_widget_image_set_sized(ui_widget_t *w, const char *path, int width,
                               int height);

/** Release the variant and drop the request from the visibility list. */
void ui_widget_image_release(ui_widget_t *w);

/**
 * Refresh the target request from the widget's box and background-size.
 * Returns the decoded canvas when it is complete, otherwise NULL.
 */
ui_image_t *ui_widget_image_prepare(ui_widget_t *w);

/** Canvas currently usable for painting, or NULL when not ready. */
ui_image_t *ui_widget_get_background_image(ui_widget_t *w);

void ui_widget_image_update_visibility(void);

#endif
