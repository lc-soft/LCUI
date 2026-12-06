/*
 * lib/ui/src/ui_image.h
 *
 * Copyright (c) 2023-2026, Liu Chao <hello@lcui.dev> All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * This file is part of LCUI, distributed under the MIT License found
 * in the LICENSE.TXT file in the root directory of this source tree.
 */

#ifndef LIB_UI_SRC_UI_IMAGE_H
#define LIB_UI_SRC_UI_IMAGE_H

#include <stdbool.h>
#include <stddef.h>

#include <ui/image.h>

void ui_init_image_loader(void);
void ui_destroy_image_loader(void);

typedef enum ui_image_query_result {
        UI_IMAGE_QUERY_PENDING,
        UI_IMAGE_QUERY_READY,
        UI_IMAGE_QUERY_ERROR,
} ui_image_query_result_t;

/**
 * Non-blocking target query used by the UI thread.
 *
 * When the source metadata is unknown this only enqueues a probe on the loader
 * thread; it never stats or opens a file on the caller. Once READY it computes
 * the target from the cached header.
 */
ui_image_query_result_t ui_image_query_target_async(
    const char *path, const ui_image_request_t *req, int *width, int *height,
    ui_image_variant_kind_t *kind, size_t *file_size, int *source_width,
    int *source_height);

/** Probe counter used by tests to prove no UI-thread file IO happens. */
void ui_image_probe_reset_counter(void);
size_t ui_image_probe_get_count(void);

#endif
