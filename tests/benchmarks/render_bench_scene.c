#include <pandagl.h>
#include <ui/metrics.h>
#include <ui/prototype.h>
#include <ui/style.h>
#include "render_bench.h"

#define TILE_X 12
#define TILE_Y 12

static const char label[] = "CPU raster";
static const pd_glyph_bitmap_t *glyphs[sizeof(label) - 1];

static void paint_label(ui_widget_t *w, pd_context_t *paint,
                        ui_widget_actual_style_t *style)
{
        size_t i;
        pd_pos_t pen;
        pd_pos_t origin = { ui_compute(5) - paint->rect.x,
                            ui_compute(20) - paint->rect.y };

        for (i = 0; i < sizeof(glyphs) / sizeof(*glyphs); ++i) {
                pen.x = origin.x + glyphs[i]->left;
                pen.y = origin.y - glyphs[i]->top;
                pd_canvas_mix_glyph_bitmap(&paint->canvas, pen, glyphs[i],
                                           pd_rgb(10, 20, 30));
                origin.x += glyphs[i]->metrics.hori_advance;
        }
}

int bench_scene_build(bench_scene_t *scene, bench_scene_kind_t kind)
{
        int x, y, font;
        size_t i;
        ui_widget_t *tile, *text;

        scene->kind = kind;
        scene->width = 848;
        scene->height = 632;
        scene->root = ui_root();
        ui_widget_resize(scene->root, (float)scene->width,
                         (float)scene->height);
        ui_widget_set_style_string(scene->root, "background-color", "#ffffff");
        if (kind != BENCH_SOLID) {
                font = pd_font_get_id("inconsolata", 0, 0);
                for (i = 0; i < sizeof(glyphs) / sizeof(*glyphs); ++i) {
                        if (pd_font_cache_get_bitmap((unsigned char)label[i],
                                                     font, 14,
                                                     &glyphs[i]) != 0) {
                                return 1;
                        }
                }
                ui_create_widget_prototype("bench-label", NULL)->paint =
                    paint_label;
        }
        for (y = 0; y < BENCH_TILE_ROWS; ++y) {
                for (x = 0; x < BENCH_TILE_COLS; ++x) {
                        tile = ui_create_widget(NULL);
                        ui_widget_set_style_string(tile, "position",
                                                   "absolute");
                        ui_widget_set_style_string(tile, "background-color",
                                                   "#5080b0");
                        ui_widget_resize(tile, 62, 42);
                        ui_widget_move(tile, (float)(TILE_X + 69 * x),
                                       (float)(TILE_Y + 51 * y));
                        ui_widget_append(scene->root, tile);
                        scene->grid[y * BENCH_TILE_COLS + x] = tile;
                        if (x < 4 && y == 0) {
                                scene->tiles[x] = tile;
                        }
                        if (kind == BENCH_SOLID) {
                                continue;
                        }
                        if (kind == BENCH_ROUNDED || kind == BENCH_OPACITY) {
                                ui_widget_set_style_string(
                                    tile, "border-radius", "10px");
                        }
                        if (kind == BENCH_OPACITY) {
                                ui_widget_set_style_string(tile, "opacity",
                                                           "0.5");
                        }
                        text = ui_create_widget("bench-label");
                        ui_widget_resize(text, 62, 30);
                        ui_widget_append(tile, text);
                }
        }
        return 0;
}

bool bench_scene_check(const bench_scene_t *scene, const pd_canvas_t *canvas)
{
        unsigned x, y;
        bool ink = false;
        pd_color_t bg = pd_canvas_get_pixel(canvas, 0, 0);
        pd_color_t fill = pd_canvas_get_pixel(canvas, TILE_X + 32, TILE_Y + 32);
        pd_color_t corner = pd_canvas_get_pixel(canvas, TILE_X, TILE_Y);

        if (bg.r != 255 || bg.g != 255 || bg.b != 255) {
                return false;
        }
        if (scene->kind == BENCH_OPACITY) {
                if (fill.r < 164 || fill.r > 170 || fill.g < 188 ||
                    fill.g > 194 || fill.b < 212 || fill.b > 218) {
                        return false;
                }
        } else if (fill.r != 80 || fill.g != 128 || fill.b != 176) {
                return false;
        }
        if (scene->kind >= BENCH_ROUNDED && corner.r < 250) {
                return false;
        }
        if (scene->kind == BENCH_SOLID) {
                return true;
        }
        for (y = TILE_Y + 5; y < TILE_Y + 23; ++y) {
                for (x = TILE_X + 5; x < TILE_X + 55; ++x) {
                        pd_color_t p = pd_canvas_get_pixel(canvas, x, y);
                        if (p.r + 10 < fill.r) {
                                ink = true;
                        }
                }
        }
        return ink;
}

#ifdef _WIN32
void bench_scene_spread(bench_scene_t *scene, float width, float height)
{
        int x, y;
        float dx = width / BENCH_TILE_COLS, dy = height / BENCH_TILE_ROWS;
        float tile_width = dx < 69 ? dx * 62 / 69 : 62;
        float tile_height = dy < 51 ? dy * 42 / 51 : 42;

        for (y = 0; y < BENCH_TILE_ROWS; ++y) {
                for (x = 0; x < BENCH_TILE_COLS; ++x) {
                        ui_widget_t *tile =
                            scene->grid[y * BENCH_TILE_COLS + x];

                        ui_widget_resize(tile, tile_width, tile_height);
                        ui_widget_move(tile, (x + 0.5f) * dx - tile_width / 2,
                                       (y + 0.5f) * dy - tile_height / 2);
                }
        }
        scene->tiles[0] = scene->grid[3 * BENCH_TILE_COLS + 3];
        scene->tiles[1] = scene->grid[3 * BENCH_TILE_COLS + 9];
        scene->tiles[2] = scene->grid[9 * BENCH_TILE_COLS + 3];
        scene->tiles[3] = scene->grid[9 * BENCH_TILE_COLS + 9];
}

bool bench_scene_invalidate(bench_scene_t *scene, bench_damage_t damage)
{
        size_t i;
        ui_rect_t rect = { 12, 6, 32, 32 };

        if (damage == BENCH_SMALL || damage == BENCH_FRAGMENTED) {
                /* Preserve equal logical areas even on small clients. */
                for (i = 0; i < 4; ++i) {
                        const ui_rect_t *box = &scene->tiles[i]->border_box;

                        if (rect.width > box->width) {
                                rect.width = box->width;
                        }
                        if (rect.height > box->height) {
                                rect.height = box->height;
                        }
                        if (rect.x + rect.width > box->width) {
                                rect.x = 0;
                        }
                        if (rect.y + rect.height > box->height) {
                                rect.y = 0;
                        }
                }
        }
        switch (damage) {
        case BENCH_NONE:
                return true;
        case BENCH_FULL:
                return ui_widget_mark_dirty_rect(scene->root, NULL,
                                                 UI_BOX_TYPE_BORDER_BOX);
        case BENCH_SMALL:
                return ui_widget_mark_dirty_rect(scene->tiles[0], &rect,
                                                 UI_BOX_TYPE_BORDER_BOX);
        case BENCH_FRAGMENTED:
                rect.width *= 0.5f;
                rect.height *= 0.5f;
                for (i = 0; i < 4; ++i) {
                        if (!ui_widget_mark_dirty_rect(
                                scene->tiles[i], &rect,
                                UI_BOX_TYPE_BORDER_BOX)) {
                                return false;
                        }
                }
                return true;
        }
        return false;
}
#endif
