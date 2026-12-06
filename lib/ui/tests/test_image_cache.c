#include <ctest.h>

#include "ui_image_cache.h"

void test_image_cache(void)
{
        ui_image_source_t *src = ui_image_source_get("a.jpg");
        ui_image_variant_key_t k1 = { "a.jpg", 128, 100,
                                      UI_IMAGE_VARIANT_THUMB };
        ui_image_variant_key_t k2 = { "a.jpg", 256, 100,
                                      UI_IMAGE_VARIANT_THUMB };
        ui_image_variant_key_t k3 = { "a.jpg", 1024, 100,
                                      UI_IMAGE_VARIANT_FULL };
        ui_image_t *v1 = ui_image_variant_alloc(src, &k1, 128, 96);
        ui_image_t *v2 = ui_image_variant_alloc(src, &k2, 256, 192);
        ui_image_t *v3 = ui_image_variant_alloc(src, &k3, 1024, 768);
        ui_image_cache_stats_t stats;

        ctest_equal_bool("source reused", ui_image_source_get("a.jpg") == src,
                         true);
        ctest_equal_bool("same key reuses variant",
                         ui_image_variant_alloc(src, &k1, 128, 96) == v1, true);
        ui_image_variant_release(v1);

        ui_image_variant_pin(v3, true);
        ui_image_cache_set_limits(1, 1);
        ui_image_variant_release(v1);
        ui_image_variant_release(v2);
        ui_image_cache_collect();
        ui_image_cache_get_stats(&stats);
        ctest_equal_bool("pinned full survives",
                         ui_image_variant_find(src, &k3) == v3, true);
        ctest_equal_bool("unpinned thumb evicted",
                         ui_image_variant_find(src, &k1) == NULL, true);
        ctest_equal_bool("second thumb evicted",
                         ui_image_variant_find(src, &k2) == NULL, true);

        ui_image_variant_pin(v3, false);
        ui_image_variant_release(v3);
        ui_image_cache_collect();
        ctest_equal_bool("unpinned full evicted",
                         ui_image_variant_find(src, &k3) == NULL, true);

        {
                ui_image_source_t *huge = ui_image_source_get("huge.jpg");
                ui_image_variant_key_t key = { "huge.jpg", 2560, 100,
                                               UI_IMAGE_VARIANT_THUMB };

                ctest_equal_bool(
                    "alloc rejects axis over 100000",
                    ui_image_variant_alloc(huge, &key, 120000, 100) == NULL,
                    true);
                ctest_equal_bool(
                    "alloc rejects pixel over budget",
                    ui_image_variant_alloc(huge, &key, 20000, 20000) == NULL,
                    true);
                ctest_equal_bool(
                    "alloc accepts normal thumbnail",
                    ui_image_variant_alloc(huge, &key, 2560, 128) != NULL,
                    true);
        }
}
