/*
 * lib/ui/src/ui_image_cache.c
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
#include <sys/stat.h>

#include <pandagl.h>
#include <yutil.h>

#include "ui_image_cache.h"
#include "ui_image_target.h"

static bool ui_image_cache_inited;
static dict_t *ui_image_sources;
static dict_type_t ui_image_source_dict_type;
static dict_type_t ui_image_variant_dict_type;
static list_t ui_image_full_lru;
static list_t ui_image_thumb_lru;
static size_t ui_image_full_bytes;
static size_t ui_image_thumb_bytes;
static size_t ui_image_full_count;
static size_t ui_image_thumb_count;
static size_t ui_image_full_limit = 64 * 1024 * 1024;
static size_t ui_image_thumb_limit = 32 * 1024 * 1024;
static size_t ui_image_cache_hits;
static size_t ui_image_cache_misses;
static size_t ui_image_cache_evicts;

typedef struct ui_image_probe_entry {
        ui_image_source_t *source;
        list_node_t node;
} ui_image_probe_entry_t;

static list_t ui_image_probe_queue;
static size_t ui_image_probe_count;

static void ui_image_cache_init(void)
{
        if (ui_image_cache_inited) {
                return;
        }
        ui_image_cache_inited = true;
        dict_init_string_key_type(&ui_image_source_dict_type);
        dict_init_string_key_type(&ui_image_variant_dict_type);
        ui_image_sources = dict_create(&ui_image_source_dict_type, NULL);
        list_create(&ui_image_full_lru);
        list_create(&ui_image_thumb_lru);
        list_create(&ui_image_probe_queue);
}

ui_image_source_t *ui_image_source_get(const char *path)
{
        ui_image_source_t *src;

        ui_image_cache_init();
        src = dict_fetch_value(ui_image_sources, path);
        if (src) {
                return src;
        }
        src = calloc(1, sizeof(ui_image_source_t));
        if (!src) {
                return NULL;
        }
        src->path = y_strdup(path);
        src->variants = dict_create(&ui_image_variant_dict_type, NULL);
        if (!src->path || !src->variants) {
                free(src->path);
                free(src);
                return NULL;
        }
        dict_add(ui_image_sources, src->path, src);
        return src;
}

ui_image_source_t *ui_image_source_lookup(const char *path)
{
        if (!path) {
                return NULL;
        }
        ui_image_cache_init();
        return dict_fetch_value(ui_image_sources, path);
}

bool ui_image_probe_meta(ui_image_source_t *src)
{
        pd_error_t err;
        pd_image_reader_t *reader;
        struct stat st;

        if (!src) {
                return false;
        }
        if (src->meta_state == UI_IMAGE_META_READY) {
                return true;
        }
        /* ERROR is terminal; missing/corrupt paths must not be re-opened every
         * frame. A future retry API can reset the state explicitly. */
        if (src->meta_state == UI_IMAGE_META_ERROR ||
            src->meta_state == UI_IMAGE_META_PROBING) {
                return false;
        }
        src->meta_state = UI_IMAGE_META_PROBING;
        src->probe_queued = false;
        ui_image_probe_count++;
        if (stat(src->path, &st) == 0) {
                src->file_size = (size_t)st.st_size;
        }
        reader = pd_image_reader_create_from_file(src->path);
        if (!reader) {
                logger_info("[ui-image] probe failed to open: %s\n", src->path);
                src->meta_state = UI_IMAGE_META_ERROR;
                return false;
        }
        err = pd_image_reader_read_header(reader);
        if (err == PD_OK) {
                src->header = reader->header;
                src->meta_state = UI_IMAGE_META_READY;
                logger_info("[ui-image] probe ok: %s %ux%u file=%zu\n",
                            src->path, src->header.width, src->header.height,
                            src->file_size);
        } else {
                logger_info("[ui-image] probe header error %d: %s\n", (int)err,
                            src->path);
                src->meta_state = UI_IMAGE_META_ERROR;
        }
        pd_image_reader_destroy(reader);
        return err == PD_OK;
}

void ui_image_probe_enqueue(ui_image_source_t *src)
{
        ui_image_probe_entry_t *entry;

        if (!src || src->probe_queued ||
            src->meta_state != UI_IMAGE_META_UNKNOWN) {
                return;
        }
        entry = calloc(1, sizeof(ui_image_probe_entry_t));
        if (!entry) {
                return;
        }
        logger_debug("[ui-image] probe enqueue: %s\n", src->path);
        entry->source = src;
        entry->node.data = entry;
        src->probe_queued = true;
        list_append_node(&ui_image_probe_queue, &entry->node);
}

void ui_image_probe_process(void)
{
        list_node_t *node;
        ui_image_probe_entry_t *entry;
        ui_image_source_t *src;

        ui_image_cache_init();
        while ((node = list_get_first_node(&ui_image_probe_queue)) != NULL) {
                entry = node->data;
                src = entry->source;
                list_unlink(&ui_image_probe_queue, node);
                free(entry);
                if (src && src->meta_state == UI_IMAGE_META_UNKNOWN) {
                        src->probe_queued = false;
                        ui_image_probe_meta(src);
                }
        }
}

void ui_image_probe_reset_counter(void)
{
        ui_image_probe_count = 0;
}

size_t ui_image_probe_get_count(void)
{
        return ui_image_probe_count;
}

void ui_image_source_set_preview(ui_image_source_t *src, pd_canvas_t *canvas)
{
        size_t size, x, y;
        int bpp;
        unsigned char *dst;
        const unsigned char *row;

        if (!src || !canvas || !canvas->bytes) {
                return;
        }
        /* The public preview contract is tightly packed RGBA with a
         * width * 4 stride, independent of the decoder's ARGB/RGB layout. */
        size = (size_t)canvas->width * 4 * canvas->height;
        if (!src->preview) {
                src->preview = calloc(1, sizeof(ui_image_preview_t));
                if (!src->preview) {
                        return;
                }
        } else {
                free(src->preview->pixels);
        }
        src->preview->pixels = malloc(size);
        if (!src->preview->pixels) {
                free(src->preview);
                src->preview = NULL;
                return;
        }
        bpp = canvas->bytes_per_pixel;
        dst = src->preview->pixels;
        for (y = 0; y < canvas->height; ++y) {
                row = canvas->bytes + y * canvas->bytes_per_row;
                for (x = 0; x < canvas->width; ++x) {
                        const unsigned char *p = row + x * bpp;

                        /* Canvas stores BGRA/BGR. */
                        dst[0] = p[2];
                        dst[1] = p[1];
                        dst[2] = p[0];
                        dst[3] = bpp >= 4 ? p[3] : 255;
                        dst += 4;
                }
        }
        src->preview->width = canvas->width;
        src->preview->height = canvas->height;
        src->preview->size = size;
}

void ui_image_cache_destroy(void)
{
        dict_entry_t *entry;
        dict_iterator_t *iter;
        ui_image_cache_variant_t *variant;

        if (!ui_image_cache_inited) {
                return;
        }
        iter = dict_get_safe_iterator(ui_image_sources);
        while ((entry = dict_next(iter))) {
                ui_image_source_t *src = dict_get_val(entry);
                dict_t *variants = (dict_t *)src->variants;

                while (dict_size(variants) > 0) {
                        dict_iterator_t *viter = dict_get_iterator(variants);
                        dict_entry_t *ventry = dict_next(viter);

                        variant = dict_get_val(ventry);
                        dict_destroy_iterator(viter);
                        dict_delete(variants, variant->dict_key);
                        if (variant->kind == UI_IMAGE_VARIANT_FULL) {
                                list_unlink(&ui_image_full_lru,
                                            &variant->lru_node);
                        } else {
                                list_unlink(&ui_image_thumb_lru,
                                            &variant->lru_node);
                        }
                        list_destroy_without_node(&variant->listeners, free);
                        pd_canvas_destroy(&variant->image.data);
                        free(variant->dict_key);
                        free(variant);
                }
                dict_destroy(variants);
                if (src->preview) {
                        free(src->preview->pixels);
                        free(src->preview);
                }
                free(src->path);
                free(src);
        }
        dict_destroy_iterator(iter);
        dict_destroy(ui_image_sources);
        ui_image_sources = NULL;
        list_destroy_without_node(&ui_image_probe_queue, free);
        list_destroy(&ui_image_full_lru, NULL);
        list_destroy(&ui_image_thumb_lru, NULL);
        ui_image_cache_inited = false;
        ui_image_full_bytes = 0;
        ui_image_thumb_bytes = 0;
        ui_image_full_count = 0;
        ui_image_thumb_count = 0;
        ui_image_cache_hits = 0;
        ui_image_cache_misses = 0;
        ui_image_cache_evicts = 0;
        ui_image_probe_count = 0;
}

static void ui_image_variant_make_key(const ui_image_variant_key_t *key,
                                      char *buf, size_t size)
{
        snprintf(buf, size, "%s|%d|%d|%d", key->path ? key->path : "",
                 key->target_long, key->dpi_percent, (int)key->kind);
}

static ui_image_cache_variant_t *ui_image_variant_cast(ui_image_t *img)
{
        return (ui_image_cache_variant_t *)img;
}

ui_image_t *ui_image_variant_find(ui_image_source_t *src,
                                  const ui_image_variant_key_t *key)
{
        char keybuf[1024];
        ui_image_cache_variant_t *variant;

        if (!src || !key) {
                return NULL;
        }
        ui_image_cache_init();
        ui_image_variant_make_key(key, keybuf, sizeof(keybuf));
        variant = dict_fetch_value((dict_t *)src->variants, keybuf);
        return variant ? &variant->image : NULL;
}

ui_image_t *ui_image_variant_alloc(ui_image_source_t *src,
                                   const ui_image_variant_key_t *key, int width,
                                   int height)
{
        char keybuf[1024];
        ui_image_cache_variant_t *variant;
        list_t *lru;
        size_t *bytes;
        size_t *count;
        size_t pixels;

        if (!src || !key || width < 1 || height < 1) {
                return NULL;
        }
        /* Never let a malformed target reach pd_canvas_create(), which aborts
         * for axis lengths above 100000, and never allocate past the full-size
         * pixel budget. */
        if (width > UI_IMAGE_MAX_CANVAS_AXIS ||
            height > UI_IMAGE_MAX_CANVAS_AXIS) {
                logger_error("[ui-image-cache] rejected variant %dx%d: axis "
                             "exceeds %d\n",
                             width, height, UI_IMAGE_MAX_CANVAS_AXIS);
                return NULL;
        }
        if ((size_t)width * (size_t)height > UI_IMAGE_MAX_FULL_PIXELS) {
                logger_error("[ui-image-cache] rejected variant %dx%d: over "
                             "%d pixels\n",
                             width, height, UI_IMAGE_MAX_FULL_PIXELS);
                return NULL;
        }
        ui_image_cache_init();
        ui_image_variant_make_key(key, keybuf, sizeof(keybuf));
        variant = dict_fetch_value((dict_t *)src->variants, keybuf);
        if (variant) {
                variant->refs++;
                lru = variant->kind == UI_IMAGE_VARIANT_FULL
                          ? &ui_image_full_lru
                          : &ui_image_thumb_lru;
                list_unlink(lru, &variant->lru_node);
                list_insert_node(lru, 0, &variant->lru_node);
                ui_image_cache_hits++;
                return &variant->image;
        }

        variant = calloc(1, sizeof(ui_image_cache_variant_t));
        if (!variant) {
                return NULL;
        }
        variant->dict_key = y_strdup(keybuf);
        variant->source = src;
        variant->kind = key->kind;
        variant->refs = 1;
        variant->width = width;
        variant->height = height;
        variant->image.path = src->path;
        variant->image.state = UI_IMAGE_STATE_PENDING;
        variant->image.error = PD_OK;
        pd_canvas_init(&variant->image.data);
        variant->image.data.color_type = PD_COLOR_TYPE_ARGB;
        list_create(&variant->listeners);
        if (!variant->dict_key ||
            pd_canvas_create(&variant->image.data, width, height) != 0) {
                list_destroy(&variant->listeners, NULL);
                free(variant->dict_key);
                free(variant);
                return NULL;
        }
        pixels = (size_t)width * (size_t)height;
        variant->bytes = pixels * variant->image.data.bytes_per_pixel;
        variant->lru_node.data = variant;
        if (variant->kind == UI_IMAGE_VARIANT_FULL) {
                lru = &ui_image_full_lru;
                bytes = &ui_image_full_bytes;
                count = &ui_image_full_count;
        } else {
                lru = &ui_image_thumb_lru;
                bytes = &ui_image_thumb_bytes;
                count = &ui_image_thumb_count;
        }
        list_insert_node(lru, 0, &variant->lru_node);
        *bytes += variant->bytes;
        *count += 1;
        dict_add((dict_t *)src->variants, variant->dict_key, variant);
        ui_image_cache_misses++;
        return &variant->image;
}

void ui_image_variant_release(ui_image_t *img)
{
        ui_image_cache_variant_t *variant;

        if (!img) {
                return;
        }
        variant = ui_image_variant_cast(img);
        if (variant->refs > 0) {
                variant->refs--;
        }
}

void ui_image_variant_sync_bytes(ui_image_t *img)
{
        ui_image_cache_variant_t *variant;
        size_t new_bytes;

        if (!img) {
                return;
        }
        variant = ui_image_variant_cast(img);
        if (img->data.mem_size > 0) {
                new_bytes = img->data.mem_size;
        } else if (variant->width > 0 && variant->height > 0) {
                new_bytes = (size_t)variant->width * (size_t)variant->height *
                            img->data.bytes_per_pixel;
        } else {
                return;
        }
        if (new_bytes == variant->bytes) {
                return;
        }
        if (variant->kind == UI_IMAGE_VARIANT_FULL) {
                if (new_bytes > variant->bytes) {
                        ui_image_full_bytes += new_bytes - variant->bytes;
                } else {
                        ui_image_full_bytes -= variant->bytes - new_bytes;
                }
        } else {
                if (new_bytes > variant->bytes) {
                        ui_image_thumb_bytes += new_bytes - variant->bytes;
                } else {
                        ui_image_thumb_bytes -= variant->bytes - new_bytes;
                }
        }
        variant->bytes = new_bytes;
}

bool ui_image_variant_pin(ui_image_t *img, bool pin)
{
        ui_image_cache_variant_t *variant;

        if (!img) {
                return false;
        }
        variant = ui_image_variant_cast(img);
        variant->pins = pin ? 1 : 0;
        return true;
}

static bool ui_image_cache_evict(list_t *lru, size_t *bytes, size_t *count)
{
        list_node_t *node;
        ui_image_cache_variant_t *variant;

        for (node = list_get_last_node(lru); node && node->data;
             node = node->prev) {
                variant = node->data;
                if (variant->refs > 0 || variant->pins > 0 || variant->queued ||
                    variant->pending_events > 0) {
                        continue;
                }
                list_unlink(lru, &variant->lru_node);
                dict_delete((dict_t *)variant->source->variants,
                            variant->dict_key);
                *bytes -= variant->bytes;
                *count -= 1;
                ui_image_cache_evicts++;
                list_destroy_without_node(&variant->listeners, free);
                pd_canvas_destroy(&variant->image.data);
                free(variant->dict_key);
                free(variant);
                return true;
        }
        return false;
}

void ui_image_cache_collect(void)
{
        ui_image_cache_init();
        while (ui_image_full_bytes > ui_image_full_limit) {
                if (!ui_image_cache_evict(&ui_image_full_lru,
                                          &ui_image_full_bytes,
                                          &ui_image_full_count)) {
                        logger_debug("[ui-image-cache] full tier over budget: "
                                     "%zu > %zu bytes (all pinned)\n",
                                     ui_image_full_bytes, ui_image_full_limit);
                        break;
                }
        }
        while (ui_image_thumb_bytes > ui_image_thumb_limit) {
                if (!ui_image_cache_evict(&ui_image_thumb_lru,
                                          &ui_image_thumb_bytes,
                                          &ui_image_thumb_count)) {
                        logger_debug("[ui-image-cache] thumb tier over budget: "
                                     "%zu > %zu bytes (all pinned)\n",
                                     ui_image_thumb_bytes,
                                     ui_image_thumb_limit);
                        break;
                }
        }
}

void ui_image_cache_set_limits(size_t full_bytes, size_t thumb_bytes)
{
        ui_image_full_limit = full_bytes;
        ui_image_thumb_limit = thumb_bytes;
}

void ui_image_cache_get_stats(ui_image_cache_stats_t *stats)
{
        if (!stats) {
                return;
        }
        ui_image_cache_init();
        stats->full_bytes = ui_image_full_bytes;
        stats->thumb_bytes = ui_image_thumb_bytes;
        stats->full_limit = ui_image_full_limit;
        stats->thumb_limit = ui_image_thumb_limit;
        stats->full_count = ui_image_full_count;
        stats->thumb_count = ui_image_thumb_count;
        stats->hit_count = ui_image_cache_hits;
        stats->miss_count = ui_image_cache_misses;
        stats->evict_count = ui_image_cache_evicts;
}
