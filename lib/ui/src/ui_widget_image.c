/*
 * lib/ui/src/ui_widget_image.c
 *
 * Copyright (c) 2026, Liu Chao <hello@lcui.dev> All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * This file is part of LCUI, distributed under the MIT License found
 * in the LICENSE.TXT file in the root directory of this source tree.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <css.h>
#include <ui/base.h>
#include <ui/image.h>
#include <ui/style.h>

#include "ui_image.h"
#include "ui_image_loader.h"
#include "ui_widget.h"
#include "ui_widget_image.h"
#include "ui_widget_style.h"

#define UI_WIDGET_IMAGE_SMALL_PIXELS (256 * 256)
#define UI_WIDGET_IMAGE_SMALL_BYTES (128 * 1024)

/** list_t<ui_widget_image_t> */
static list_t ui_widget_image_list;
static bool ui_widget_image_list_inited;

static void ui_widget_image_on_event(ui_image_event_t *e);

static void ui_widget_image_ensure_list(void)
{
        if (!ui_widget_image_list_inited) {
                ui_widget_image_list_inited = true;
                list_create(&ui_widget_image_list);
        }
}

static ui_widget_image_t *ui_widget_image_ensure(ui_widget_t *w)
{
        ui_widget_image_t *image;

        if (w->image) {
                return w->image;
        }
        ui_widget_image_ensure_list();
        image = calloc(1, sizeof(ui_widget_image_t));
        if (!image) {
                return NULL;
        }
        image->widget = w;
        image->loading = UI_IMAGE_LOADING_AUTO;
        image->state = UI_WIDGET_IMAGE_NONE;
        image->node.data = image;
        list_append_node(&ui_widget_image_list, &image->node);
        w->image = image;
        return image;
}

ui_widget_image_t *ui_widget_get_image_request(ui_widget_t *w)
{
        return w ? w->image : NULL;
}

static void ui_widget_image_release_resource(ui_widget_image_t *image)
{
        if (!image || !image->resource) {
                return;
        }
        if (image->pinned) {
                ui_image_pin(image->resource, false);
                image->pinned = false;
        }
        ui_image_off_load(image->resource, ui_widget_image_on_event, image);
        ui_image_off_error(image->resource, ui_widget_image_on_event, image);
        ui_image_off_preview(image->resource, ui_widget_image_on_event, image);
        /* Drop a still-queued request so offscreen widgets do not keep
         * decoding work in the loader. */
        ui_image_loader_cancel(image->resource);
        ui_image_destroy(image->resource);
        image->resource = NULL;
        image->state = UI_WIDGET_IMAGE_NONE;
        image->dirty = true;
}

static void ui_widget_image_detach(ui_widget_image_t *image)
{
        if (!image) {
                return;
        }
        ui_widget_image_release_resource(image);
        list_unlink(&ui_widget_image_list, &image->node);
        free(image->path);
        free(image);
}

void ui_widget_image_release(ui_widget_t *w)
{
        ui_widget_image_t *image;

        if (!w || !w->image) {
                return;
        }
        image = w->image;
        w->image = NULL;
        ui_widget_image_detach(image);
}

void ui_widget_image_set_url(ui_widget_t *w, const char *path)
{
        ui_widget_image_t *image;

        if (!w) {
                return;
        }
        image = ui_widget_image_ensure(w);
        if (!image) {
                return;
        }
        if ((!path && !image->path) ||
            (path && image->path && strcmp(path, image->path) == 0)) {
                return;
        }
        ui_widget_image_release_resource(image);
        free(image->path);
        image->path = path ? y_strdup(path) : NULL;
        image->explicit_size = false;
        image->has_target = false;
        image->state = UI_WIDGET_IMAGE_NONE;
        image->dirty = true;
}

void ui_widget_image_set_sized(ui_widget_t *w, const char *path, int width,
                               int height)
{
        ui_widget_image_t *image;

        if (!w) {
                return;
        }
        image = ui_widget_image_ensure(w);
        if (!image) {
                return;
        }
        if (!image->path || !path || strcmp(image->path, path) != 0) {
                ui_widget_image_release_resource(image);
                free(image->path);
                image->path = path ? y_strdup(path) : NULL;
                image->has_target = false;
                image->state = UI_WIDGET_IMAGE_NONE;
        }
        image->explicit_size = true;
        image->explicit_req.width = width;
        image->explicit_req.height = height;
        image->explicit_req.fit = UI_IMAGE_FIT_CONTAIN;
        image->explicit_req.full = false;
        image->dirty = true;
}

static void ui_widget_image_get_box(ui_widget_t *w, ui_rect_t *box)
{
        switch (w->computed_style.type_bits.background_clip) {
        case CSS_BACKGROUND_CLIP_PADDING_BOX:
                *box = w->padding_box;
                break;
        case CSS_BACKGROUND_CLIP_CONTENT_BOX:
                *box = w->content_box;
                break;
        default:
                *box = w->border_box;
                break;
        }
}

static void ui_widget_image_make_request(ui_widget_t *w,
                                         ui_image_request_t *req)
{
        /* Read the authored style: resolve_background() rewrites the computed
         * background width/height to pixel values, which would flip a contain
         * request to FILL on the next reflow. */
        css_computed_style_t *s = &w->specified_style;
        ui_widget_image_t *image = w->image;
        ui_rect_t box;
        int width, height;

        if (image && image->explicit_size) {
                *req = image->explicit_req;
                return;
        }
        ui_widget_image_get_box(w, &box);
        width = (int)box.width;
        height = (int)box.height;
        if (width < 1 || height < 1) {
                req->width = 0;
                req->height = 0;
                req->fit = UI_IMAGE_FIT_CONTAIN;
                req->full = false;
                return;
        }
        req->width = width;
        req->height = height;
        req->full = false;
        if (s->type_bits.background_width == CSS_BACKGROUND_SIZE_COVER ||
            s->type_bits.background_height == CSS_BACKGROUND_SIZE_COVER) {
                req->fit = UI_IMAGE_FIT_COVER;
        } else if (s->type_bits.background_width ==
                       CSS_BACKGROUND_SIZE_CONTAIN ||
                   s->type_bits.background_height ==
                       CSS_BACKGROUND_SIZE_CONTAIN) {
                req->fit = UI_IMAGE_FIT_CONTAIN;
        } else if (s->type_bits.background_width == CSS_BACKGROUND_SIZE_AUTO &&
                   s->type_bits.background_height == CSS_BACKGROUND_SIZE_AUTO) {
                req->width = 0;
                req->height = 0;
                req->fit = UI_IMAGE_FIT_CONTAIN;
        } else {
                /* 100% 100% and single-value sizes decode with cover rules and
                 * stretch at paint time. */
                req->fit = UI_IMAGE_FIT_FILL;
        }
}

static bool ui_widget_image_is_small(int width, int height, size_t file_size)
{
        long long pixels = (long long)width * (long long)height;

        return pixels <= UI_WIDGET_IMAGE_SMALL_PIXELS &&
               file_size <= UI_WIDGET_IMAGE_SMALL_BYTES;
}

ui_image_t *ui_widget_image_prepare(ui_widget_t *w)
{
        ui_image_query_result_t result;
        ui_image_request_t candidate;
        ui_widget_image_t *image;
        ui_image_variant_kind_t kind;
        size_t file_size = 0;
        int width, height, source_width = 0, source_height = 0;

        if (!w) {
                return NULL;
        }
        if (!w->computed_style.background_image) {
                if (w->image) {
                        ui_widget_image_release(w);
                }
                return NULL;
        }
        image = ui_widget_image_ensure(w);
        if (!image) {
                return NULL;
        }
        if (!image->path ||
            strcmp(image->path, w->computed_style.background_image) != 0) {
                ui_widget_image_set_url(w, w->computed_style.background_image);
        }
        if (!image->path) {
                return NULL;
        }
        ui_widget_image_make_request(w, &candidate);
        result = ui_image_query_target_async(image->path, &candidate, &width,
                                             &height, &kind, &file_size,
                                             &source_width, &source_height);
        logger_debug("[ui-image] prepare path=%s box=%dx%d result=%d "
                     "target=%dx%d source=%dx%d file=%zu\n",
                     image->path, candidate.width, candidate.height,
                     (int)result, width, height, source_width, source_height,
                     file_size);
        if (result == UI_IMAGE_QUERY_PENDING) {
                if (image->state != UI_WIDGET_IMAGE_PENDING) {
                        image->state = UI_WIDGET_IMAGE_PENDING;
                        image->dirty = true;
                }
                return NULL;
        }
        if (result == UI_IMAGE_QUERY_ERROR) {
                logger_info("[ui-image] probe failed: %s\n", image->path);
                image->state = UI_WIDGET_IMAGE_ERROR;
                image->dirty = true;
                return NULL;
        }
        if (!image->has_target || image->target_width != width ||
            image->target_height != height || image->target_kind != kind) {
                logger_info("[ui-image] target set: %s %dx%d kind=%d\n",
                            image->path, width, height, (int)kind);
                ui_widget_image_release_resource(image);
                image->target_width = width;
                image->target_height = height;
                image->target_kind = kind;
                image->has_target = true;
                image->req = candidate;
                image->dirty = true;
        }
        /* Small-image eager uses intrinsic pixels, not the bucket target. */
        if (image->loading == UI_IMAGE_LOADING_AUTO &&
            ui_widget_image_is_small(source_width, source_height, file_size)) {
                image->loading = UI_IMAGE_LOADING_EAGER;
        }
        if (image->resource &&
            image->resource->state == UI_IMAGE_STATE_COMPLETE &&
            image->resource->error == PD_OK) {
                return image->resource;
        }
        return NULL;
}

ui_image_t *ui_widget_get_background_image(ui_widget_t *w)
{
        if (!w || !w->image || !w->image->resource) {
                return NULL;
        }
        if (w->image->resource->state != UI_IMAGE_STATE_COMPLETE ||
            w->image->resource->error != PD_OK) {
                return NULL;
        }
        return w->image->resource;
}

static void ui_widget_image_on_event(ui_image_event_t *e)
{
        ui_widget_image_t *image = e->data;
        ui_widget_t *w;

        if (!image || !image->widget) {
                return;
        }
        w = image->widget;
        switch (e->type) {
        case UI_IMAGE_EVENT_LOAD:
                image->state = UI_WIDGET_IMAGE_READY;
                if (image->visible && image->resource && !image->pinned) {
                        ui_image_pin(image->resource, true);
                        image->pinned = true;
                }
                if (w->computed_style.background_image) {
                        ui_widget_resolve_background(w);
                }
                break;
        case UI_IMAGE_EVENT_ERROR:
                image->state = UI_WIDGET_IMAGE_ERROR;
                break;
        case UI_IMAGE_EVENT_PREVIEW:
                break;
        default:
                return;
        }
        ui_widget_mark_dirty_rect(w, NULL, UI_BOX_TYPE_GRAPH_BOX);
}

static void ui_widget_image_subscribe(ui_widget_image_t *image)
{
        ui_image_on_load(image->resource, ui_widget_image_on_event, image);
        ui_image_on_error(image->resource, ui_widget_image_on_event, image);
        ui_image_on_preview(image->resource, ui_widget_image_on_event, image);
}

void ui_widget_image_update_visibility(void)
{
        list_node_t *node;
        ui_widget_image_t *image;
        ui_widget_t *w;
        bool visible;

        ui_widget_image_ensure_list();
        for (list_each(node, &ui_widget_image_list)) {
                bool wants_probe;

                image = node->data;
                if (!image->path || !image->widget) {
                        continue;
                }
                if (image->state == UI_WIDGET_IMAGE_ERROR) {
                        continue;
                }
                w = image->widget;
                visible = ui_widget_is_visible(w) && ui_widget_in_viewport(w);
                if (visible != image->visible) {
                        logger_info("[ui-image] %s %s\n", image->path,
                                    visible ? "visible" : "hidden");
                }
                image->visible = visible;
                /* EAGER requests may probe/decode offscreen; LAZY only when
                 * visible; AUTO waits for visibility (no prefetch window yet).
                 */
                wants_probe =
                    visible || image->loading == UI_IMAGE_LOADING_EAGER;
                if (!wants_probe) {
                        if (image->resource) {
                                ui_widget_image_release_resource(image);
                        }
                        continue;
                }
                if (!image->has_target) {
                        ui_widget_image_prepare(w);
                }
                if (image->state == UI_WIDGET_IMAGE_ERROR) {
                        continue;
                }
                if (!image->resource && image->has_target) {
                        image->resource =
                            ui_image_request(image->path, &image->req);
                        logger_info("[ui-image] request path=%s target=%dx%d "
                                    "kind=%d -> %p\n",
                                    image->path, image->target_width,
                                    image->target_height,
                                    (int)image->target_kind,
                                    (void *)image->resource);
                        if (image->resource) {
                                image->state = UI_WIDGET_IMAGE_PENDING;
                                ui_widget_image_subscribe(image);
                        } else {
                                image->state = UI_WIDGET_IMAGE_ERROR;
                        }
                }
                if (image->resource && image->state == UI_WIDGET_IMAGE_READY &&
                    !image->pinned) {
                        ui_image_pin(image->resource, true);
                        image->pinned = true;
                }
        }
}

void ui_image_update_visibility(void)
{
        ui_widget_image_update_visibility();
}

void ui_widget_set_background_image_url_sized(ui_widget_t *w, const char *path,
                                              int width, int height)
{
        char *url;

        if (!w || !path) {
                return;
        }
        ui_widget_image_set_sized(w, path, width, height);
        url = malloc(sizeof(char) * (strlen(path) + 10));
        if (!url) {
                return;
        }
        sprintf(url, "url(%s)", path);
        ui_widget_set_style_string(w, "background-image", url);
        free(url);
}

void ui_widget_set_image_loading(ui_widget_t *w, ui_image_loading_t mode)
{
        ui_widget_image_t *image;

        if (!w) {
                return;
        }
        image = ui_widget_image_ensure(w);
        if (!image) {
                return;
        }
        image->loading = mode;
        image->dirty = true;
}

void ui_widget_set_image_preview(ui_widget_t *w, bool enable)
{
        ui_widget_image_t *image;

        if (!w) {
                return;
        }
        image = ui_widget_image_ensure(w);
        if (!image) {
                return;
        }
        image->preview = enable;
        image->dirty = true;
}
