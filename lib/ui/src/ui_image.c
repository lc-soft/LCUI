/*
 * lib/ui/src/ui_image.c
 *
 * Copyright (c) 2023-2026, Liu Chao <hello@lcui.dev> All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * This file is part of LCUI, distributed under the MIT License found
 * in the LICENSE.TXT file in the root directory of this source tree.
 */

#include <stdlib.h>

#include <pandagl.h>
#include <ui/image.h>

#include "ui_image.h"
#include "ui_image_cache.h"
#include "ui_image_loader.h"
#include "ui_image_target.h"

#define UI_IMAGE_DPI_PERCENT 100

static ui_image_cache_variant_t *ui_image_variant_cast(ui_image_t *image)
{
        return (ui_image_cache_variant_t *)image;
}

ui_image_t *ui_get_image(const char *path)
{
        ui_image_variant_key_t key;
        ui_image_source_t *src;

        if (!path) {
                return NULL;
        }
        ui_image_loader_lock();
        src = ui_image_source_lookup(path);
        if (!src) {
                ui_image_loader_unlock();
                return NULL;
        }
        key.path = path;
        key.target_long = 0;
        key.dpi_percent = UI_IMAGE_DPI_PERCENT;
        key.kind = UI_IMAGE_VARIANT_FULL;
        {
                ui_image_t *image = ui_image_variant_find(src, &key);

                ui_image_loader_unlock();
                return image;
        }
}

ui_image_t *ui_image_create(const char *path)
{
        ui_image_request_t req = { 0, 0, UI_IMAGE_FIT_CONTAIN, true };

        return ui_image_request(path, &req);
}

ui_image_t *ui_image_request(const char *path, const ui_image_request_t *req)
{
        ui_image_request_t natural = { 0, 0, UI_IMAGE_FIT_CONTAIN, false };
        ui_image_variant_key_t key;
        ui_image_source_t *src;
        ui_image_cache_variant_t *variant;
        ui_image_variant_kind_t kind;
        int target_width, target_height;

        if (!path) {
                return NULL;
        }
        if (!req) {
                req = &natural;
        }
        ui_image_loader_lock();
        src = ui_image_source_get(path);
        if (!src || !ui_image_probe_meta(src)) {
                ui_image_loader_unlock();
                return NULL;
        }
        if (!ui_image_compute_target(req, (int)src->header.width,
                                     (int)src->header.height, 1.f,
                                     &target_width, &target_height, &kind)) {
                ui_image_loader_unlock();
                return NULL;
        }
        key.path = path;
        key.target_long =
            kind == UI_IMAGE_VARIANT_FULL
                ? 0
                : (target_width > target_height ? target_width : target_height);
        key.dpi_percent = UI_IMAGE_DPI_PERCENT;
        key.kind = kind;

        variant = (ui_image_cache_variant_t *)ui_image_variant_alloc(
            src, &key, target_width, target_height);
        logger_info("[ui-image] request: %s target=%dx%d kind=%d variant=%p "
                    "state=%d\n",
                    path, target_width, target_height, (int)kind,
                    (void *)variant, variant ? (int)variant->image.state : -1);
        if (variant && variant->image.state != UI_IMAGE_STATE_LOADING) {
                ui_image_loader_push(&variant->image,
                                     req->full ? UI_IMAGE_PRIORITY_PINNED
                                               : UI_IMAGE_PRIORITY_VISIBLE);
        }
        ui_image_loader_unlock();
        if (!variant) {
                return NULL;
        }
        ui_image_notify_loader();
        return &variant->image;
}

void ui_image_destroy(ui_image_t *image)
{
        if (!image) {
                return;
        }
        ui_image_loader_lock();
        ui_image_variant_release(image);
        ui_image_loader_unlock();
}

bool ui_image_pin(ui_image_t *image, bool pinned)
{
        bool ok;

        if (!image) {
                return false;
        }
        ui_image_loader_lock();
        ok = ui_image_variant_pin(image, pinned);
        ui_image_loader_unlock();
        return ok;
}

const ui_image_preview_t *ui_image_get_preview(ui_image_t *image)
{
        ui_image_cache_variant_t *variant;

        const ui_image_preview_t *preview;

        if (!image) {
                return NULL;
        }
        variant = ui_image_variant_cast(image);
        ui_image_loader_lock();
        preview = variant->source ? variant->source->preview : NULL;
        ui_image_loader_unlock();
        return preview;
}

bool ui_image_add_event_listener(ui_image_t *image, ui_image_event_type_t type,
                                 ui_image_event_handler_t handler, void *data)
{
        ui_image_cache_variant_t *variant;
        ui_image_listener_t *listener;
        ui_image_event_t ev;
        bool complete;
        bool has_preview;

        if (!image) {
                return false;
        }
        variant = ui_image_variant_cast(image);
        ui_image_loader_lock();
        complete = image->state == UI_IMAGE_STATE_COMPLETE;
        has_preview = variant->source && variant->source->preview != NULL;
        /* A complete image can still emit a future PREVIEW mutation when the
         * preview pass has not run yet, so keep that listener registered. */
        if (!complete || (type == UI_IMAGE_EVENT_PREVIEW && !has_preview)) {
                listener = malloc(sizeof(ui_image_listener_t));
                if (!listener) {
                        ui_image_loader_unlock();
                        return false;
                }
                listener->type = type;
                listener->handler = handler;
                listener->data = data;
                listener->node.data = listener;
                list_append_node(&variant->listeners, &listener->node);
                ui_image_loader_unlock();
                return true;
        }
        ui_image_loader_unlock();

        ev.type = type;
        ev.image = image;
        ev.data = data;
        if ((image->error == PD_OK && type == UI_IMAGE_EVENT_LOAD) ||
            (image->error != PD_OK && type == UI_IMAGE_EVENT_ERROR) ||
            (type == UI_IMAGE_EVENT_PREVIEW && has_preview)) {
                if (handler) {
                        handler(&ev);
                }
        }
        return true;
}

bool ui_image_remove_event_listener(ui_image_t *image,
                                    ui_image_event_type_t type,
                                    ui_image_event_handler_t handler,
                                    void *data)
{
        list_node_t *node, *next;
        ui_image_cache_variant_t *variant;
        ui_image_listener_t *listener;
        bool removed = false;

        if (!image) {
                return false;
        }
        variant = ui_image_variant_cast(image);
        ui_image_loader_lock();
        for (node = list_get_first_node(&variant->listeners); node;
             node = next) {
                next = node->next;
                listener = node->data;
                if (listener->type == type && listener->handler == handler &&
                    listener->data == data) {
                        list_unlink(&variant->listeners, node);
                        free(listener);
                        removed = true;
                }
        }
        ui_image_loader_unlock();
        return removed;
}

ui_image_query_result_t ui_image_query_target_async(
    const char *path, const ui_image_request_t *req, int *width, int *height,
    ui_image_variant_kind_t *kind, size_t *file_size, int *source_width,
    int *source_height)
{
        ui_image_source_t *src;
        ui_image_query_result_t result = UI_IMAGE_QUERY_ERROR;
        bool wake_loader = false;

        if (!path || !req || !width || !height || !kind) {
                return UI_IMAGE_QUERY_ERROR;
        }
        *width = 0;
        *height = 0;
        if (file_size) {
                *file_size = 0;
        }
        if (source_width) {
                *source_width = 0;
        }
        if (source_height) {
                *source_height = 0;
        }
        ui_image_loader_lock();
        src = ui_image_source_get(path);
        if (!src) {
                ui_image_loader_unlock();
                return UI_IMAGE_QUERY_ERROR;
        }
        if (src->meta_state == UI_IMAGE_META_READY) {
                if (ui_image_compute_target(req, (int)src->header.width,
                                            (int)src->header.height, 1.f, width,
                                            height, kind)) {
                        result = UI_IMAGE_QUERY_READY;
                }
                if (file_size) {
                        *file_size = src->file_size;
                }
                if (source_width) {
                        *source_width = (int)src->header.width;
                }
                if (source_height) {
                        *source_height = (int)src->header.height;
                }
                ui_image_loader_unlock();
                return result;
        }
        if (src->meta_state == UI_IMAGE_META_UNKNOWN) {
                ui_image_probe_enqueue(src);
                result = UI_IMAGE_QUERY_PENDING;
                wake_loader = true;
        } else if (src->meta_state == UI_IMAGE_META_PROBING) {
                result = UI_IMAGE_QUERY_PENDING;
        } else {
                result = UI_IMAGE_QUERY_ERROR;
        }
        logger_debug("[ui-image] query: %s meta=%d req=%dx%d -> result=%d "
                     "target=%dx%d\n",
                     path, (int)src->meta_state, req->width, req->height,
                     (int)result, *width, *height);
        ui_image_loader_unlock();
        if (wake_loader) {
                /* Wake the loader as soon as a probe is queued; otherwise it
                 * only notices the work on its 1s timeout, which delays the
                 * first paint of CSS background images. */
                ui_image_notify_loader();
        }
        return result;
}

void ui_image_set_cache_limits(size_t full_bytes, size_t thumb_bytes)
{
        ui_image_loader_lock();
        ui_image_cache_set_limits(full_bytes, thumb_bytes);
        ui_image_loader_unlock();
}

void ui_image_get_cache_stats(ui_image_cache_stats_t *stats)
{
        ui_image_loader_lock();
        ui_image_cache_get_stats(stats);
        ui_image_loader_unlock();
}

void ui_image_set_preview_threshold(int long_edge)
{
        ui_image_set_preview_threshold_internal(long_edge);
}

void ui_load_images(void)
{
        ui_image_load_pending();
}

void ui_process_image_events(void)
{
        ui_image_process_mutations();
}

void ui_clear_images(void)
{
        ui_image_clear_cache();
}

void ui_init_image_loader(void)
{
        ui_image_loader_init();
}

void ui_destroy_image_loader(void)
{
        ui_image_loader_destroy();
}

void ui_set_image_loader_callback(void (*callback)(ui_image_t *))
{
        ui_image_set_loader_callback(callback);
}
