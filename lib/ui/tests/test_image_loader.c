#include <ctest.h>

#include "ui_image.h"
#include "ui_image_cache.h"
#include "ui_image_loader.h"

static int64_t test_now;

static int64_t test_now_cb(void)
{
        return test_now;
}

void test_image_loader(void)
{
        ui_image_source_t *src = ui_image_source_get("b.jpg");
        ui_image_variant_key_t k1 = { "b.jpg", 128, 100,
                                      UI_IMAGE_VARIANT_THUMB };
        ui_image_variant_key_t k2 = { "b.jpg", 256, 100,
                                      UI_IMAGE_VARIANT_THUMB };
        ui_image_variant_key_t k3 = { "b.jpg", 384, 100,
                                      UI_IMAGE_VARIANT_THUMB };
        ui_image_t *a = ui_image_variant_alloc(src, &k1, 128, 96);
        ui_image_t *b = ui_image_variant_alloc(src, &k2, 256, 192);
        ui_image_t *c = ui_image_variant_alloc(src, &k3, 384, 288);

        ui_image_loader_set_now(test_now_cb);
        test_now = 0;
        ui_image_loader_push(a, UI_IMAGE_PRIORITY_BACKGROUND);
        ui_image_loader_push(b, UI_IMAGE_PRIORITY_VISIBLE);
        ui_image_loader_push(c, UI_IMAGE_PRIORITY_PREFETCH);
        ctest_equal_bool("visible first", ui_image_loader_pop() == b, true);
        ctest_equal_bool("prefetch second", ui_image_loader_pop() == c, true);
        ctest_equal_bool("background last", ui_image_loader_pop() == a, true);
        ctest_equal_bool("queue empty", ui_image_loader_count() == 0, true);

        test_now = 0;
        ui_image_loader_push(a, UI_IMAGE_PRIORITY_BACKGROUND);
        test_now = 3000;
        ui_image_loader_push(c, UI_IMAGE_PRIORITY_PREFETCH);
        ctest_equal_bool("aged background first", ui_image_loader_pop() == a,
                         true);
        ui_image_loader_pop();

        /* Offscreen requests are cancelled out of the queue. */
        test_now = 0;
        ui_image_loader_push(a, UI_IMAGE_PRIORITY_BACKGROUND);
        ui_image_loader_push(b, UI_IMAGE_PRIORITY_VISIBLE);
        ui_image_loader_push(c, UI_IMAGE_PRIORITY_PREFETCH);
        ctest_equal_bool("cancel queued request", ui_image_loader_cancel(b),
                         true);
        ctest_equal_int("cancel removes the entry",
                        (int)ui_image_loader_count(), 2);
        ctest_equal_bool("cancel is not repeatable", ui_image_loader_cancel(b),
                         false);
        ctest_equal_bool("cancelled request never pops",
                         ui_image_loader_pop() != b, true);
        ui_image_loader_pop();
        ui_image_loader_pop();
}

static int loader_notify_count;

static void on_loader_notify(ui_image_t *image)
{
        (void)image;
        ++loader_notify_count;
}

void test_image_probe(void)
{
        int width, height;
        ui_image_variant_kind_t kind;
        ui_image_request_t req = { 64, 64, UI_IMAGE_FIT_CONTAIN, false };
        ui_image_source_t *src = ui_image_source_get("test_image_reader.jpg");

        ctest_equal_bool("probe ok", ui_image_probe_meta(src), true);
        ctest_equal_int("probe width", src->header.width, 91);
        ctest_equal_int("probe height", src->header.height, 69);
        ctest_equal_bool("probe cached", src->meta_state == UI_IMAGE_META_READY,
                         true);

        /* Querying an unknown image only enqueues a probe. The loader thread
         * must be woken up instead of waiting for its periodic timeout. */
        loader_notify_count = 0;
        ui_set_image_loader_callback(on_loader_notify);
        ctest_equal_int(
            "unknown image should return pending",
            (int)ui_image_query_target_async("notify-probe.jpg", &req, &width,
                                             &height, &kind, NULL, NULL, NULL),
            UI_IMAGE_QUERY_PENDING);
        ui_set_image_loader_callback(NULL);
        ctest_equal_bool("probe enqueue should wake the loader",
                         loader_notify_count > 0, true);
}
