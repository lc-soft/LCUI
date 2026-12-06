#ifndef LIB_UI_SRC_UI_IMAGE_CACHE_H
#define LIB_UI_SRC_UI_IMAGE_CACHE_H

#include <stdbool.h>
#include <stddef.h>

#include <pandagl.h>
#include <yutil.h>
#include <ui/image.h>

typedef struct ui_image_source ui_image_source_t;

typedef enum ui_image_meta_state {
        UI_IMAGE_META_UNKNOWN,
        UI_IMAGE_META_PROBING,
        UI_IMAGE_META_READY,
        UI_IMAGE_META_ERROR,
} ui_image_meta_state_t;

struct ui_image_source {
        char *path;
        void *variants;
        pd_image_header_t header;
        size_t file_size;
        ui_image_meta_state_t meta_state;
        bool probe_queued;
        ui_image_preview_t *preview;
};

typedef struct ui_image_variant_key {
        const char *path;
        int target_long;
        int dpi_percent;
        ui_image_variant_kind_t kind;
} ui_image_variant_key_t;

typedef struct ui_image_listener {
        ui_image_event_type_t type;
        ui_image_event_handler_t handler;
        void *data;
        list_node_t node;
} ui_image_listener_t;

/**
 * Cache variant. `image` must stay the first member because the public API
 * hands out `&variant->image` and casts it back internally.
 */
typedef struct ui_image_cache_variant {
        ui_image_t image;
        ui_image_source_t *source;
        char *dict_key;
        size_t bytes;
        unsigned refs;
        unsigned pins;
        unsigned pending_events;
        bool queued;
        int width;
        int height;
        ui_image_variant_kind_t kind;
        list_t listeners;
        list_node_t lru_node;
} ui_image_cache_variant_t;

ui_image_source_t *ui_image_source_get(const char *path);
ui_image_source_t *ui_image_source_lookup(const char *path);

/** Blocking probe (stat + read_header). Caller must hold the loader mutex. */
bool ui_image_probe_meta(ui_image_source_t *src);

/** Queue a probe for the loader thread. Caller must hold the loader mutex. */
void ui_image_probe_enqueue(ui_image_source_t *src);

/** Drain queued probes. Caller must hold the loader mutex. */
void ui_image_probe_process(void);
void ui_image_probe_reset_counter(void);
size_t ui_image_probe_get_count(void);
void ui_image_source_set_preview(ui_image_source_t *src, pd_canvas_t *canvas);
void ui_image_cache_destroy(void);

ui_image_t *ui_image_variant_alloc(ui_image_source_t *src,
                                   const ui_image_variant_key_t *key, int width,
                                   int height);
ui_image_t *ui_image_variant_find(ui_image_source_t *src,
                                  const ui_image_variant_key_t *key);
void ui_image_variant_release(ui_image_t *img);
bool ui_image_variant_pin(ui_image_t *img, bool pin);

/** Recompute tier accounting from the decoded canvas after buffer creation. */
void ui_image_variant_sync_bytes(ui_image_t *img);

void ui_image_cache_set_limits(size_t full_bytes, size_t thumb_bytes);
void ui_image_cache_collect(void);
void ui_image_cache_get_stats(ui_image_cache_stats_t *stats);

#endif
