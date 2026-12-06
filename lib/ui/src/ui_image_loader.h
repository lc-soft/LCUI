#ifndef LIB_UI_SRC_UI_IMAGE_LOADER_H
#define LIB_UI_SRC_UI_IMAGE_LOADER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <ui/image.h>

typedef enum ui_image_priority {
        UI_IMAGE_PRIORITY_PINNED,
        UI_IMAGE_PRIORITY_VISIBLE,
        UI_IMAGE_PRIORITY_PREFETCH,
        UI_IMAGE_PRIORITY_BACKGROUND,
} ui_image_priority_t;

void ui_image_loader_init(void);
void ui_image_loader_destroy(void);

void ui_image_loader_push(ui_image_t *img, ui_image_priority_t priority);
ui_image_t *ui_image_loader_pop(void);

/** Remove a still-queued variant; decoded/loading variants cannot be cancelled.
 */
bool ui_image_loader_cancel(ui_image_t *img);
size_t ui_image_loader_count(void);
void ui_image_loader_set_now(int64_t (*now)(void));

void ui_image_loader_lock(void);
void ui_image_loader_unlock(void);

/** Decode queued variants. Called from the loader thread. */
void ui_image_load_pending(void);

/** Dispatch queued LOAD / ERROR / PREVIEW mutations. UI thread only. */
void ui_image_process_mutations(void);

/** Drop unpinned, unreferenced variants that exceed the cache budget. */
void ui_image_clear_cache(void);

void ui_image_set_loader_callback(void (*callback)(ui_image_t *));
void ui_image_notify_loader(void);

void ui_image_set_preview_threshold_internal(int long_edge);
int ui_image_get_preview_threshold(void);

#endif
