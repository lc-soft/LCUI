/*
 * lib/ui/src/ui_image_loader.c
 *
 * Copyright (c) 2026, Liu Chao <hello@lcui.dev> All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * This file is part of LCUI, distributed under the MIT License found
 * in the LICENSE.TXT file in the root directory of this source tree.
 */

#include <stdlib.h>

#include <pandagl.h>
#include <thread.h>
#include <yutil.h>

#include "ui_image_cache.h"
#include "ui_image_loader.h"

#define UI_IMAGE_AGING_MS 2000
#define UI_IMAGE_PREVIEW_DENOM 8
#define UI_IMAGE_DEFAULT_PREVIEW_THRESHOLD 512

typedef struct ui_image_loader_entry {
        ui_image_t *image;
        ui_image_priority_t priority;
        int64_t enqueue_time;
        list_node_t node;
} ui_image_loader_entry_t;

typedef struct ui_image_mutation {
        ui_image_cache_variant_t *variant;
        ui_image_event_type_t type;
        float progress;
        list_node_t node;
} ui_image_mutation_t;

static struct {
        bool inited;
        thread_mutex_t mutex;
        list_t queue;
        list_t mutations;
        int64_t (*now)(void);
        void (*callback)(ui_image_t *);
        int preview_threshold;
} ui_image_loader_state = { .now = y_gettime,
                            .preview_threshold =
                                UI_IMAGE_DEFAULT_PREVIEW_THRESHOLD };

static void ui_image_loader_ensure(void)
{
        if (ui_image_loader_state.inited) {
                return;
        }
        ui_image_loader_state.inited = true;
        thread_mutex_init(&ui_image_loader_state.mutex);
        list_create(&ui_image_loader_state.queue);
        list_create(&ui_image_loader_state.mutations);
        if (!ui_image_loader_state.now) {
                ui_image_loader_state.now = y_gettime;
        }
}

void ui_image_loader_init(void)
{
        ui_image_loader_ensure();
}

void ui_image_loader_lock(void)
{
        ui_image_loader_ensure();
        thread_mutex_lock(&ui_image_loader_state.mutex);
}

void ui_image_loader_unlock(void)
{
        thread_mutex_unlock(&ui_image_loader_state.mutex);
}

static int ui_image_loader_effective_priority(
    const ui_image_loader_entry_t *entry, int64_t now)
{
        int priority = (int)entry->priority;

        if (priority > (int)UI_IMAGE_PRIORITY_VISIBLE &&
            now - entry->enqueue_time >= UI_IMAGE_AGING_MS) {
                priority--;
        }
        return priority;
}

void ui_image_loader_set_now(int64_t (*now)(void))
{
        ui_image_loader_state.now = now ? now : y_gettime;
}

void ui_image_loader_push(ui_image_t *img, ui_image_priority_t priority)
{
        list_node_t *node;
        ui_image_loader_entry_t *entry;

        if (!img) {
                return;
        }
        ui_image_loader_ensure();
        for (node = list_get_first_node(&ui_image_loader_state.queue); node;
             node = node->next) {
                entry = node->data;
                if (entry->image == img) {
                        entry->priority = priority;
                        entry->enqueue_time = ui_image_loader_state.now();
                        ((ui_image_cache_variant_t *)img)->queued = true;
                        return;
                }
        }
        entry = calloc(1, sizeof(ui_image_loader_entry_t));
        if (!entry) {
                return;
        }
        entry->image = img;
        entry->priority = priority;
        entry->enqueue_time = ui_image_loader_state.now();
        entry->node.data = entry;
        ((ui_image_cache_variant_t *)img)->queued = true;
        list_append_node(&ui_image_loader_state.queue, &entry->node);
}

ui_image_t *ui_image_loader_pop(void)
{
        list_node_t *node, *best_node = NULL;
        ui_image_loader_entry_t *entry, *best = NULL;
        int64_t now;
        int best_priority = 0;

        ui_image_loader_ensure();
        now = ui_image_loader_state.now();
        for (node = list_get_first_node(&ui_image_loader_state.queue); node;
             node = node->next) {
                int priority;

                entry = node->data;
                priority = ui_image_loader_effective_priority(entry, now);
                if (!best || priority < best_priority ||
                    (priority == best_priority &&
                     entry->enqueue_time < best->enqueue_time)) {
                        best = entry;
                        best_node = node;
                        best_priority = priority;
                }
        }
        if (!best) {
                return NULL;
        }
        list_unlink(&ui_image_loader_state.queue, best_node);
        {
                ui_image_t *img = best->image;

                ((ui_image_cache_variant_t *)img)->queued = false;
                free(best);
                return img;
        }
}

bool ui_image_loader_cancel(ui_image_t *img)
{
        list_node_t *node;
        ui_image_loader_entry_t *entry;

        bool cancelled = false;

        if (!img) {
                return false;
        }
        ui_image_loader_lock();
        for (node = list_get_first_node(&ui_image_loader_state.queue); node;
             node = node->next) {
                entry = node->data;
                if (entry->image != img) {
                        continue;
                }
                list_unlink(&ui_image_loader_state.queue, node);
                ((ui_image_cache_variant_t *)img)->queued = false;
                free(entry);
                cancelled = true;
                break;
        }
        ui_image_loader_unlock();
        return cancelled;
}

size_t ui_image_loader_count(void)
{
        ui_image_loader_ensure();
        return ui_image_loader_state.queue.length;
}

static void ui_image_loader_add_mutation(ui_image_cache_variant_t *variant,
                                         ui_image_event_type_t type)
{
        ui_image_mutation_t *mutation;

        mutation = malloc(sizeof(ui_image_mutation_t));
        if (!mutation) {
                return;
        }
        mutation->variant = variant;
        mutation->type = type;
        mutation->progress = variant->image.progress;
        mutation->node.data = mutation;
        variant->pending_events++;
        list_append_node(&ui_image_loader_state.mutations, &mutation->node);
}

static void ui_image_loader_build_preview(ui_image_cache_variant_t *variant)
{
        pd_canvas_t canvas;
        pd_error_t err;
        pd_image_reader_t *reader;
        ui_image_source_t *src = variant->source;
        int long_edge =
            variant->width > variant->height ? variant->width : variant->height;
        int width, height;

        if (!src || src->preview) {
                return;
        }
        if (src->header.type != PD_JPEG_READER &&
            src->header.type != PD_JPEG_IMAGE) {
                return;
        }
        if (long_edge <= ui_image_loader_state.preview_threshold) {
                return;
        }
        width = (int)(src->header.width + UI_IMAGE_PREVIEW_DENOM - 1) /
                UI_IMAGE_PREVIEW_DENOM;
        height = (int)(src->header.height + UI_IMAGE_PREVIEW_DENOM - 1) /
                 UI_IMAGE_PREVIEW_DENOM;
        if (width < 1) {
                width = 1;
        }
        if (height < 1) {
                height = 1;
        }
        reader = pd_image_reader_create_from_file(src->path);
        if (!reader) {
                return;
        }
        err = pd_image_reader_read_header(reader);
        if (err == PD_OK) {
                pd_canvas_init(&canvas);
                pd_image_reader_set_target_size(reader, width, height);
                err = pd_image_reader_read_data(reader, &canvas);
                if (err == PD_OK) {
                        ui_image_source_set_preview(src, &canvas);
                        if (src->preview) {
                                ui_image_loader_add_mutation(
                                    variant, UI_IMAGE_EVENT_PREVIEW);
                        }
                }
                pd_canvas_destroy(&canvas);
        }
        pd_image_reader_destroy(reader);
}

static void ui_image_loader_decode(ui_image_cache_variant_t *variant)
{
        pd_error_t err;
        pd_image_reader_t *reader;
        ui_image_source_t *src = variant->source;

        if (!variant) {
                return;
        }
        if (variant->image.state == UI_IMAGE_STATE_COMPLETE) {
                /* A cached variant may still be missing its preview pass;
                 * rebuild it when a later request asks for one. */
                ui_image_loader_build_preview(variant);
                return;
        }
        if (variant->image.state != UI_IMAGE_STATE_PENDING) {
                return;
        }
        if (!src) {
                variant->image.state = UI_IMAGE_STATE_COMPLETE;
                variant->image.error = PD_ERROR_NOT_FOUND;
                ui_image_loader_add_mutation(variant, UI_IMAGE_EVENT_ERROR);
                return;
        }
        variant->image.state = UI_IMAGE_STATE_LOADING;
        variant->image.progress = 0;
        logger_info("[ui-image] decode start: %s target=%dx%d\n", src->path,
                    variant->width, variant->height);
        if (!ui_image_probe_meta(src)) {
                logger_info("[ui-image] decode probe failed: %s\n", src->path);
                variant->image.state = UI_IMAGE_STATE_COMPLETE;
                variant->image.error = PD_ERROR_IMAGE_HEADER_INVALID;
                ui_image_loader_add_mutation(variant, UI_IMAGE_EVENT_ERROR);
                return;
        }
        ui_image_loader_add_mutation(variant, UI_IMAGE_EVENT_PROGRESS);

        ui_image_loader_build_preview(variant);

        reader = pd_image_reader_create_from_file(src->path);
        if (!reader) {
                variant->image.state = UI_IMAGE_STATE_COMPLETE;
                variant->image.error = PD_ERROR_NOT_FOUND;
                ui_image_loader_add_mutation(variant, UI_IMAGE_EVENT_ERROR);
                return;
        }
        err = pd_image_reader_read_header(reader);
        if (err == PD_OK) {
                pd_image_reader_set_target_size(reader, variant->width,
                                                variant->height);
                err = pd_image_reader_read_data(reader, &variant->image.data);
        }
        pd_image_reader_destroy(reader);
        if (err == PD_OK) {
                ui_image_variant_sync_bytes(&variant->image);
        }

        variant->image.state = UI_IMAGE_STATE_COMPLETE;
        if (err == PD_OK) {
                variant->image.error = PD_OK;
                variant->image.progress = 100.f;
                logger_info("[ui-image] decode ok: %s %ux%u\n", src->path,
                            variant->image.data.width,
                            variant->image.data.height);
                ui_image_loader_add_mutation(variant, UI_IMAGE_EVENT_PROGRESS);
                ui_image_loader_add_mutation(variant, UI_IMAGE_EVENT_LOAD);
        } else {
                variant->image.error = err;
                variant->image.progress = 0.f;
                logger_info("[ui-image] decode error %d: %s\n", (int)err,
                            src->path);
                ui_image_loader_add_mutation(variant, UI_IMAGE_EVENT_ERROR);
        }
}

void ui_image_load_pending(void)
{
        ui_image_t *image;

        ui_image_loader_lock();
        ui_image_probe_process();
        ui_image_loader_unlock();
        /* Decode one variant per lock acquisition so the UI thread can process
         * events, cancel offscreen requests, or insert a higher-priority item
         * between variants instead of waiting for the whole batch. */
        for (;;) {
                ui_image_loader_lock();
                image = ui_image_loader_pop();
                if (!image) {
                        ui_image_loader_unlock();
                        break;
                }
                ui_image_loader_decode((ui_image_cache_variant_t *)image);
                ui_image_loader_unlock();
        }
        /* Enforce the cache budget after every decode pass. */
        ui_image_clear_cache();
}

typedef struct ui_image_listener_snapshot {
        ui_image_event_handler_t handler;
        void *data;
} ui_image_listener_snapshot_t;

static void ui_image_loader_dispatch(ui_image_mutation_t *mutation)
{
        list_node_t *node;
        ui_image_event_t e;
        ui_image_listener_t *listener;
        ui_image_listener_snapshot_t *snapshot = NULL;
        ui_image_cache_variant_t *variant = mutation->variant;
        size_t count = 0, i, capacity = 0;

        if (!variant) {
                return;
        }
        e.type = mutation->type;
        e.image = &variant->image;
        e.data = NULL;

        /* Snapshot matching listeners before invoking any handler: handlers
         * are allowed to add/remove listeners, and iterating the live list
         * would leave dangling `next` pointers. */
        ui_image_loader_lock();
        if (mutation->type == UI_IMAGE_EVENT_PREVIEW &&
            !variant->source->preview) {
                ui_image_loader_unlock();
                return;
        }
        capacity = variant->listeners.length;
        if (capacity > 0) {
                snapshot =
                    malloc(capacity * sizeof(ui_image_listener_snapshot_t));
        }
        if (snapshot) {
                for (node = list_get_first_node(&variant->listeners); node;
                     node = node->next) {
                        listener = node->data;
                        if (listener->type != mutation->type ||
                            !listener->handler) {
                                continue;
                        }
                        snapshot[count].handler = listener->handler;
                        snapshot[count].data = listener->data;
                        count++;
                }
        }
        variant->image.progress = mutation->progress;
        ui_image_loader_unlock();

        for (i = 0; i < count; ++i) {
                e.data = snapshot[i].data;
                snapshot[i].handler(&e);
        }
        free(snapshot);
}

void ui_image_process_mutations(void)
{
        list_node_t *node;
        list_t mutations;

        ui_image_loader_ensure();
        list_create(&mutations);
        ui_image_loader_lock();
        list_concat(&mutations, &ui_image_loader_state.mutations);
        ui_image_loader_unlock();
        for (list_each(node, &mutations)) {
                ui_image_loader_dispatch(node->data);
        }
        ui_image_loader_lock();
        for (list_each(node, &mutations)) {
                ui_image_mutation_t *mutation = node->data;

                if (mutation->variant &&
                    mutation->variant->pending_events > 0) {
                        mutation->variant->pending_events--;
                }
        }
        ui_image_loader_unlock();
        list_destroy_without_node(&mutations, free);
}

void ui_image_clear_cache(void)
{
        ui_image_loader_lock();
        ui_image_cache_collect();
        ui_image_loader_unlock();
}

void ui_image_set_loader_callback(void (*callback)(ui_image_t *))
{
        ui_image_loader_state.callback = callback;
}

void ui_image_notify_loader(void)
{
        if (ui_image_loader_state.callback) {
                ui_image_loader_state.callback(NULL);
        }
}

void ui_image_set_preview_threshold_internal(int long_edge)
{
        ui_image_loader_state.preview_threshold = long_edge;
}

int ui_image_get_preview_threshold(void)
{
        return ui_image_loader_state.preview_threshold;
}

void ui_image_loader_destroy(void)
{
        ui_image_loader_ensure();
        list_destroy_without_node(&ui_image_loader_state.queue, free);
        list_destroy_without_node(&ui_image_loader_state.mutations, free);
        ui_image_cache_destroy();
        thread_mutex_destroy(&ui_image_loader_state.mutex);
        ui_image_loader_state.inited = false;
        ui_image_loader_state.callback = NULL;
}
