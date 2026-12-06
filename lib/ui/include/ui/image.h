/*
 * lib/ui/include/ui/image.h
 *
 * Copyright (c) 2023-2026, Liu Chao <hello@lcui.dev> All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * This file is part of LCUI, distributed under the MIT License found
 * in the LICENSE.TXT file in the root directory of this source tree.
 */

#ifndef LIB_UI_INCLUDE_UI_IMAGE_H
#define LIB_UI_INCLUDE_UI_IMAGE_H

#include "common.h"
#include "types.h"

#define ui_image_on ui_image_add_event_listener
#define ui_image_off ui_image_remove_event_listener

typedef enum ui_image_state {
        UI_IMAGE_STATE_PENDING,
        UI_IMAGE_STATE_LOADING,
        UI_IMAGE_STATE_COMPLETE
} ui_image_state_t;

typedef enum ui_image_event_type {
        UI_IMAGE_EVENT_LOAD,
        UI_IMAGE_EVENT_PROGRESS,
        UI_IMAGE_EVENT_ERROR,
        UI_IMAGE_EVENT_PREVIEW,
} ui_image_event_type_t;

typedef enum ui_image_fit {
        UI_IMAGE_FIT_CONTAIN,
        UI_IMAGE_FIT_COVER,
        UI_IMAGE_FIT_FILL,
        UI_IMAGE_FIT_NONE,
        UI_IMAGE_FIT_SCALE_DOWN,
} ui_image_fit_t;

typedef enum ui_image_variant_kind {
        UI_IMAGE_VARIANT_THUMB,
        UI_IMAGE_VARIANT_FULL,
} ui_image_variant_kind_t;

typedef enum ui_image_loading {
        UI_IMAGE_LOADING_AUTO,
        UI_IMAGE_LOADING_EAGER,
        UI_IMAGE_LOADING_LAZY,
} ui_image_loading_t;

typedef struct ui_image_request {
        int width;
        int height;
        ui_image_fit_t fit;
        bool full;
} ui_image_request_t;

typedef struct ui_image {
        pd_canvas_t data;
        pd_error_t error;
        ui_image_state_t state;
        char *path;
        float progress;
} ui_image_t;

/**
 * 低分辨率首 pass 预览图，RGBA、紧密排列。
 */
typedef struct ui_image_preview {
        unsigned width;
        unsigned height;
        unsigned char *pixels;
        size_t size;
} ui_image_preview_t;

typedef struct ui_image_cache_stats {
        size_t full_bytes;
        size_t thumb_bytes;
        size_t full_limit;
        size_t thumb_limit;
        size_t full_count;
        size_t thumb_count;
        size_t hit_count;
        size_t miss_count;
        size_t evict_count;
} ui_image_cache_stats_t;

typedef struct ui_image_event {
        ui_image_event_type_t type;
        ui_image_t *image;
        void *data;
} ui_image_event_t;

typedef void (*ui_image_event_handler_t)(ui_image_event_t *);

LIBUI_BEGIN_DECLS

LIBUI_PUBLIC ui_image_t *ui_get_image(const char *path);

/**
 * 创建 UIImage 对象，从指定路径加载数据
 * 注意：UIImage 对象的数据不会被立刻加载
 **/
LIBUI_PUBLIC ui_image_t *ui_image_create(const char *path);

/**
 * 按目标尺寸请求图像。相同 (path, 目标长边, DPI, kind) 会复用同一 variant。
 * 解码由 `ui_load_images()` 在 loader 线程完成，返回对象处于 PENDING 状态。
 */
LIBUI_PUBLIC ui_image_t *ui_image_request(const char *path,
                                          const ui_image_request_t *req);

/**
 * pin/unpin 图像，被 pin 的 variant 不参与缓存淘汰。
 */
LIBUI_PUBLIC bool ui_image_pin(ui_image_t *image, bool pinned);

/**
 * 返回 source 的低分辨率预览图，未生成时返回 NULL。
 */
LIBUI_PUBLIC const ui_image_preview_t *ui_image_get_preview(ui_image_t *image);

/**
 * 设置 full / thumb 两级缓存预算。
 */
LIBUI_PUBLIC void ui_image_set_cache_limits(size_t full_bytes,
                                            size_t thumb_bytes);

/**
 * 读取缓存统计信息。
 */
LIBUI_PUBLIC void ui_image_get_cache_stats(ui_image_cache_stats_t *stats);

/**
 * 设置生成预览图的目标长边阈值，目标长边大于该值时生成 1/8 预览。
 */
LIBUI_PUBLIC void ui_image_set_preview_threshold(int long_edge);

/**
 * 按可见性刷新所有带图像请求的部件：可见的请求并 pin，离屏的释放引用。
 */
LIBUI_PUBLIC void ui_image_update_visibility(void);

LIBUI_INLINE bool ui_image_valid(ui_image_t *image)
{
        return image != NULL && image->error == PD_OK &&
               image->state == UI_IMAGE_STATE_COMPLETE;
}

LIBUI_PUBLIC void ui_image_destroy(ui_image_t *image);
LIBUI_PUBLIC bool ui_image_add_event_listener(ui_image_t *image,
                                              ui_image_event_type_t type,
                                              ui_image_event_handler_t handler,
                                              void *data);
LIBUI_PUBLIC bool ui_image_remove_event_listener(
    ui_image_t *image, ui_image_event_type_t type,
    ui_image_event_handler_t handler, void *data);

LIBUI_INLINE bool ui_image_on_load(ui_image_t *image,
                                   ui_image_event_handler_t handler, void *data)
{
        return ui_image_add_event_listener(image, UI_IMAGE_EVENT_LOAD, handler,
                                           data);
}

LIBUI_INLINE bool ui_image_on_error(ui_image_t *image,
                                    ui_image_event_handler_t handler,
                                    void *data)
{
        return ui_image_add_event_listener(image, UI_IMAGE_EVENT_ERROR, handler,
                                           data);
}

LIBUI_INLINE bool ui_image_on_progress(ui_image_t *image,
                                       ui_image_event_handler_t handler,
                                       void *data)
{
        return ui_image_add_event_listener(image, UI_IMAGE_EVENT_PROGRESS,
                                           handler, data);
}

LIBUI_INLINE bool ui_image_on_preview(ui_image_t *image,
                                      ui_image_event_handler_t handler,
                                      void *data)
{
        return ui_image_add_event_listener(image, UI_IMAGE_EVENT_PREVIEW,
                                           handler, data);
}

LIBUI_INLINE bool ui_image_off_load(ui_image_t *image,
                                    ui_image_event_handler_t handler,
                                    void *data)
{
        return ui_image_remove_event_listener(image, UI_IMAGE_EVENT_LOAD,
                                              handler, data);
}

LIBUI_INLINE bool ui_image_off_error(ui_image_t *image,
                                     ui_image_event_handler_t handler,
                                     void *data)
{
        return ui_image_remove_event_listener(image, UI_IMAGE_EVENT_ERROR,
                                              handler, data);
}

LIBUI_INLINE bool ui_image_off_progress(ui_image_t *image,
                                        ui_image_event_handler_t handler,
                                        void *data)
{
        return ui_image_remove_event_listener(image, UI_IMAGE_EVENT_PROGRESS,
                                              handler, data);
}

LIBUI_INLINE bool ui_image_off_preview(ui_image_t *image,
                                       ui_image_event_handler_t handler,
                                       void *data)
{
        return ui_image_remove_event_listener(image, UI_IMAGE_EVENT_PREVIEW,
                                              handler, data);
}

/**
 * 为所有 UIImage 对象加载数据
 * 注意：该函数应在 UI 线程外调用
 **/
LIBUI_PUBLIC void ui_load_images(void);

/**
 * 处理 UIImage 的事件
 * 注意：该函数应在 UI 线程内调用
 */
LIBUI_PUBLIC void ui_process_image_events(void);

/**
 * 清理未使用的 UIImage 对象，释放内存资源
 * 注意：该函数应在 UI 线程内调用
 */
LIBUI_PUBLIC void ui_clear_images(void);

LIBUI_PUBLIC void ui_set_image_loader_callback(void (*callback)(ui_image_t *));

LIBUI_END_DECLS

#endif
