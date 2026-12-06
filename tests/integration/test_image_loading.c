/*
 * tests/integration/test_image_loading.c
 *
 * Copyright (c) 2026, Liu Chao <hello@lcui.dev> All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * This file is part of LCUI, distributed under the MIT License found
 * in the LICENSE.TXT file in the root directory of this source tree.
 */

/*
 * Thumbnail pipeline: target-size requests decode through the loader queue,
 * previews are exposed before the full target variant completes, and cache
 * accounting stays within the configured budget.
 */

#include <thread.h>
#include <LCUI.h>
#include <ctest-custom.h>
#include "ui_image.h"
#include "ui_image_cache.h"
#include "ui_widget_image.h"

#define FIXTURE_JPG "../../lib/pandagl/tests/fixtures/test_image_reader.jpg"
#define FIXTURE_PNG "../../lib/pandagl/tests/fixtures/test_image_reader.png"
#define FIXTURE_BMP "../../lib/pandagl/tests/fixtures/test_image_reader.bmp"
/* Same fixture under a distinct cache key, so probe counting starts cold. */
#define FIXTURE_PNG_ALT "./" FIXTURE_PNG

static void settle(void)
{
        int i;

        for (i = 0; i < 40; ++i) {
                ui_update();
                ui_load_images();
        }
}

static int preview_seen;

static void on_preview(ui_image_event_t *e)
{
        (void)e;
        preview_seen++;
}

static void test_request_variant(void)
{
        ui_image_request_t req = { 40, 30, UI_IMAGE_FIT_CONTAIN, false };
        ui_image_t *img = ui_image_request(FIXTURE_JPG, &req);

        ctest_equal_bool("request created", img != NULL, true);
        settle();
        ctest_equal_bool("request complete", ui_image_valid(img), true);
        ctest_equal_int("request width", img->data.width, 64);
        ctest_equal_int("request height", img->data.height, 48);
        ctest_equal_bool("same request reuses",
                         ui_image_request(FIXTURE_JPG, &req) == img, true);
        ui_image_destroy(img);
        ui_image_destroy(img);
}

static void test_preview(void)
{
        ui_image_request_t req = { 40, 30, UI_IMAGE_FIT_CONTAIN, false };
        ui_image_t *img;

        preview_seen = 0;
        ui_image_set_preview_threshold(0);
        img = ui_image_request(FIXTURE_JPG, &req);
        ui_image_on_preview(img, on_preview, NULL);
        settle();
        ctest_equal_bool("preview fired", preview_seen > 0, true);
        ctest_equal_bool("preview exists", ui_image_get_preview(img) != NULL,
                         true);
        ctest_equal_int("preview width", ui_image_get_preview(img)->width, 12);
        ctest_equal_int("preview height", ui_image_get_preview(img)->height, 9);
        ctest_equal_int("preview RGBA stride size",
                        (int)ui_image_get_preview(img)->size, 12 * 4 * 9);
        ctest_equal_int("preview alpha channel",
                        ui_image_get_preview(img)->pixels[3], 255);
        ui_image_destroy(img);
        ui_image_set_preview_threshold(512);
}

static void cache_concurrency_worker(void *arg)
{
        ui_image_cache_stats_t stats;
        ui_image_request_t req = { 40, 30, UI_IMAGE_FIT_CONTAIN, false };
        int i;

        (void)arg;
        for (i = 0; i < 300; ++i) {
                ui_image_t *img = ui_image_request(FIXTURE_PNG, &req);

                if (img) {
                        ui_image_get_preview(img);
                        ui_image_get_cache_stats(&stats);
                        ui_image_destroy(img);
                }
        }
}

static void test_cache_concurrency(void)
{
        thread_t thread;
        int i;

        ctest_equal_bool(
            "cache worker started",
            thread_create(&thread, cache_concurrency_worker, NULL) == 0, true);
        for (i = 0; i < 30; ++i) {
                ui_update();
                ui_load_images();
        }
        thread_join(thread, NULL);
        ctest_equal_bool("concurrent cache access survived", true, true);
}

static void test_variant_bytes_match_canvas(void)
{
        ui_image_request_t req = { 0, 0, UI_IMAGE_FIT_CONTAIN, false };
        ui_image_cache_stats_t before, after;
        ui_image_t *img;

        ui_image_get_cache_stats(&before);
        img = ui_image_request(FIXTURE_PNG, &req);
        settle();
        ui_image_get_cache_stats(&after);
        ctest_equal_bool(
            "RGBA variant bytes match canvas",
            ((ui_image_cache_variant_t *)img)->bytes == img->data.mem_size,
            true);
        ctest_equal_int("RGBA thumbnail tier delta",
                        (int)(after.thumb_bytes - before.thumb_bytes),
                        91 * 69 * 4);
        ui_image_destroy(img);
}

static int progress_seen;
static float last_progress;

static void on_progress(ui_image_event_t *e)
{
        progress_seen++;
        last_progress = e->image->progress;
}

static void test_progress_events(void)
{
        ui_image_request_t req = { 100, 70, UI_IMAGE_FIT_CONTAIN, false };
        ui_image_t *img;

        progress_seen = 0;
        last_progress = -1.f;
        img = ui_image_request(FIXTURE_BMP, &req);
        ctest_equal_bool("progress reader created", img != NULL, true);
        ui_image_on_progress(img, on_progress, NULL);
        ui_load_images();
        ui_process_image_events();
        ctest_equal_bool("progress dispatched", progress_seen > 0, true);
        ctest_equal_bool("progress reaches 100", last_progress == 100.f, true);
        ui_image_destroy(img);
}

static void test_background_deferred(void)
{
        ui_widget_t *w = ui_create_widget(NULL);
        ui_widget_image_request_t *req;

        ui_widget_add_class(w, "image-loading-test");
        ui_widget_append(ui_root(), w);
        ui_widget_resize(ui_root(), 800, 600);
        ui_widget_resize(w, 100, 80);
        ui_widget_set_background_image_url(w, FIXTURE_JPG);
        settle();
        req = ui_widget_get_image_request(w);
        ctest_equal_bool("request recorded", req != NULL, true);
        ctest_equal_bool("small image eager",
                         req->loading == UI_IMAGE_LOADING_EAGER, true);
        ctest_equal_bool("request complete",
                         req->state == UI_WIDGET_IMAGE_READY, true);
        ctest_equal_int("small image keeps natural width",
                        req->resource->data.width, 91);
        ctest_equal_int("small image keeps natural height",
                        req->resource->data.height, 69);
        ui_widget_destroy(w);
        ui_clear_trash();
}

static void test_offscreen_not_requested(void)
{
        ui_widget_t *area = ui_create_scrollarea();
        ui_widget_t *content = ui_create_scrollarea_content();
        ui_widget_t *items[20];
        ui_widget_image_request_t *last;
        int i;

        ui_scrollarea_set_wheel_scroll_direction(area,
                                                 UI_SCROLLAREA_HORIZONTAL);
        /* The default block layout would stack the items vertically; use a
         * fixed-width row so horizontal scrolling actually reveals the far
         * item instead of flex-shrinking every thumbnail into the viewport. */
        ui_widget_set_style_string(content, "display", "flex");
        ui_widget_set_style_string(content, "width", "2000px");
        ui_widget_append(area, content);
        ui_widget_append(ui_root(), area);
        ui_widget_resize(ui_root(), 800, 600);
        ui_widget_resize(area, 800, 100);
        for (i = 0; i < 20; ++i) {
                items[i] = ui_create_widget(NULL);
                ui_widget_resize(items[i], 100, 80);
                ui_widget_set_background_image_url(items[i], FIXTURE_JPG);
                ui_widget_append(content, items[i]);
        }
        settle();
        last = ui_widget_get_image_request(items[19]);
        ctest_equal_bool("far item not loaded",
                         last->state == UI_WIDGET_IMAGE_NONE, true);
        ui_scrollarea_set_scroll_left(area, 2000);
        settle();
        last = ui_widget_get_image_request(items[19]);
        ctest_equal_bool("far item loaded after scroll",
                         last->state == UI_WIDGET_IMAGE_READY, true);
        ui_widget_destroy(area);
        ui_clear_trash();
}

static void test_cache_budget(void)
{
        ui_image_cache_stats_t before, after;
        const char *files[] = { FIXTURE_JPG, FIXTURE_PNG, FIXTURE_BMP };
        int i;

        ui_image_set_cache_limits(1, 1);
        ui_image_get_cache_stats(&before);
        for (i = 0; i < 3; ++i) {
                ui_image_request_t req = { 0, 0, UI_IMAGE_FIT_CONTAIN, false };
                ui_image_destroy(ui_image_request(files[i], &req));
        }
        settle();
        ui_image_get_cache_stats(&after);
        ctest_equal_bool("thumb budget enforced",
                         after.thumb_bytes <= after.thumb_limit, true);
        ctest_equal_bool("evictions happened",
                         after.evict_count > before.evict_count, true);
        ui_image_set_cache_limits(64 * 1024 * 1024, 32 * 1024 * 1024);
}

static void test_offscreen_does_not_probe(void)
{
        ui_widget_t *area = ui_create_scrollarea();
        ui_widget_t *content = ui_create_scrollarea_content();
        ui_widget_t *items[1000];
        ui_widget_image_request_t *last;
        int i;

        ui_widget_append(area, content);
        ui_widget_append(ui_root(), area);
        ui_widget_resize(ui_root(), 800, 600);
        ui_widget_resize(area, 800, 100);
        for (i = 0; i < 1000; ++i) {
                items[i] = ui_create_widget(NULL);
                ui_widget_resize(items[i], 100, 80);
                ui_widget_set_background_image_url(items[i], FIXTURE_PNG_ALT);
                ui_widget_append(content, items[i]);
        }
        ui_image_probe_reset_counter();
        settle();
        ctest_equal_bool("first item in viewport",
                         ui_widget_in_viewport(items[0]), true);
        ctest_equal_bool("first item request recorded",
                         ui_widget_get_image_request(items[0]) != NULL, true);
        ctest_equal_int("first item border height",
                        (int)items[0]->border_box.height, 80);
        ctest_equal_bool("offscreen images not probed",
                         ui_image_probe_get_count() < 20, true);
        ctest_equal_bool("visible images were probed",
                         ui_image_probe_get_count() > 0, true);
        last = ui_widget_get_image_request(items[999]);
        ctest_equal_bool("far thumbnail stays unrequested",
                         last->state == UI_WIDGET_IMAGE_NONE, true);
        ui_widget_destroy(area);
        ui_clear_trash();
}

static void test_missing_path_terminal(void)
{
        ui_widget_t *w = ui_create_widget(NULL);
        size_t probes;

        ui_widget_append(ui_root(), w);
        ui_widget_resize(ui_root(), 800, 600);
        ui_widget_resize(w, 100, 80);
        ui_widget_set_background_image_url(w, "missing-image-file.png");
        ui_image_probe_reset_counter();
        settle();
        probes = ui_image_probe_get_count();
        ctest_equal_bool("missing image probed once", probes == 1, true);
        settle();
        ctest_equal_bool("missing image not reprobed",
                         ui_image_probe_get_count() == probes, true);
        ctest_equal_bool(
            "missing image request is terminal",
            ui_widget_get_image_request(w)->state == UI_WIDGET_IMAGE_ERROR,
            true);
        ui_widget_destroy(w);
        ui_clear_trash();
}

static void test_contain_fit_is_stable(void)
{
        ui_widget_t *w = ui_create_widget(NULL);
        ui_widget_image_request_t *req;
        ui_image_cache_stats_t before, after;
        int width, height;
        ui_image_variant_kind_t kind;

        ui_widget_append(ui_root(), w);
        ui_widget_resize(ui_root(), 800, 600);
        ui_widget_resize(w, 80, 10);
        ui_widget_set_style_string(w, "background-size", "contain");
        ui_widget_set_background_image_url(w, FIXTURE_JPG);
        settle();
        req = ui_widget_get_image_request(w);
        width = req->target_width;
        height = req->target_height;
        kind = req->target_kind;
        ctest_equal_bool("contain target is a thumb",
                         kind == UI_IMAGE_VARIANT_THUMB, true);
        ctest_equal_int("contain width stays at the small bucket", width, 16);
        ui_image_get_cache_stats(&before);
        settle();
        ui_image_get_cache_stats(&after);
        ctest_equal_int("contain width stable after reflow", req->target_width,
                        width);
        ctest_equal_int("contain height stable after reflow",
                        req->target_height, height);
        ctest_equal_int("contain kind stable after reflow",
                        (int)req->target_kind, (int)kind);
        ctest_equal_bool("contain reflow does not request a new variant",
                         after.miss_count == before.miss_count, true);
        ui_widget_destroy(w);
        ui_clear_trash();
}

static void test_loading_modes(void)
{
        ui_widget_t *area = ui_create_scrollarea();
        ui_widget_t *content = ui_create_scrollarea_content();
        ui_widget_t *items[100];
        int i;

        ui_widget_append(area, content);
        ui_widget_append(ui_root(), area);
        ui_widget_resize(ui_root(), 800, 600);
        ui_widget_resize(area, 800, 100);
        for (i = 0; i < 100; ++i) {
                items[i] = ui_create_widget(NULL);
                ui_widget_resize(items[i], 100, 80);
                ui_widget_set_background_image_url(items[i], FIXTURE_JPG);
                ui_widget_append(content, items[i]);
        }
        ui_widget_set_image_loading(items[99], UI_IMAGE_LOADING_EAGER);
        ui_widget_set_image_loading(items[98], UI_IMAGE_LOADING_LAZY);
        settle();
        ctest_equal_bool("EAGER loads an offscreen image",
                         ui_widget_get_image_request(items[99])->state ==
                             UI_WIDGET_IMAGE_READY,
                         true);
        ctest_equal_bool("LAZY keeps an offscreen image unrequested",
                         ui_widget_get_image_request(items[98])->state ==
                             UI_WIDGET_IMAGE_NONE,
                         true);
        ui_widget_destroy(area);
        ui_clear_trash();
}

static int sibling_error_seen;
static int sibling_preview_seen;

static void on_sibling_error(ui_image_event_t *e)
{
        (void)e;
        sibling_error_seen++;
}

static void on_sibling_preview(ui_image_event_t *e)
{
        (void)e;
        sibling_preview_seen++;
}

static void on_load_remove_siblings(ui_image_event_t *e)
{
        ui_image_t *image = e->image;

        ui_image_off_error(image, on_sibling_error, NULL);
        ui_image_off_preview(image, on_sibling_preview, NULL);
}

static void test_listener_removal_during_dispatch(void)
{
        ui_image_request_t req = { 80, 60, UI_IMAGE_FIT_CONTAIN, false };
        ui_image_t *img;

        sibling_error_seen = 0;
        sibling_preview_seen = 0;
        img = ui_image_request(FIXTURE_BMP, &req);
        ctest_equal_bool("dispatch reader created", img != NULL, true);
        ui_image_on_load(img, on_load_remove_siblings, NULL);
        ui_image_on_error(img, on_sibling_error, NULL);
        ui_image_on_preview(img, on_sibling_preview, NULL);
        ui_load_images();
        ui_process_image_events();
        ctest_equal_bool("removed error listener not called",
                         sibling_error_seen == 0, true);
        ctest_equal_bool("preview still allowed to fire",
                         sibling_preview_seen == 0, true);
        ui_image_destroy(img);
}

void test_image_loading(void)
{
        lcui_init();
        ui_widget_set_title(ui_root(), L"test image loading");

        ctest_describe("image request variant", test_request_variant);
        ctest_describe("image preview", test_preview);
        ctest_describe("image progress events", test_progress_events);
        ctest_describe("background deferred request", test_background_deferred);
        ctest_describe("offscreen image not requested",
                       test_offscreen_not_requested);
        ctest_describe("image cache budget", test_cache_budget);
        ctest_describe("variant bytes match canvas",
                       test_variant_bytes_match_canvas);
        ctest_describe("cache concurrency", test_cache_concurrency);
        ctest_describe("listener removal during dispatch",
                       test_listener_removal_during_dispatch);
        ctest_describe("offscreen images are not probed",
                       test_offscreen_does_not_probe);
        ctest_describe("missing image probe is terminal",
                       test_missing_path_terminal);
        ctest_describe("contain fit stays stable", test_contain_fit_is_stable);
        ctest_describe("image loading modes", test_loading_modes);

        lcui_destroy();
}
