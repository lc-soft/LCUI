#include <ctest.h>
#include <ui/image.h>

#include "ui_image_target.h"

void test_image_target(void)
{
        ui_image_request_t req;
        int tw, th;
        ui_image_variant_kind_t kind;

        ctest_equal_int("bucket 0", ui_image_bucket_size(0), 16);
        ctest_equal_int("bucket 16", ui_image_bucket_size(16), 16);
        ctest_equal_int("bucket 17", ui_image_bucket_size(17), 32);
        ctest_equal_int("bucket 257", ui_image_bucket_size(257), 384);
        ctest_equal_int("bucket 300", ui_image_bucket_size(300), 384);
        ctest_equal_int("bucket 385", ui_image_bucket_size(385), 512);
        ctest_equal_int("bucket 3000", ui_image_bucket_size(3000), 2560);

        req = (ui_image_request_t){ 800, 600, UI_IMAGE_FIT_CONTAIN, false };
        ctest_equal_bool(
            "contain ok",
            ui_image_compute_target(&req, 4000, 3000, 1.f, &tw, &th, &kind),
            true);
        ctest_equal_int("contain width", tw, 1024);
        ctest_equal_int("contain height", th, 768);
        ctest_equal_int("contain kind", (int)kind, UI_IMAGE_VARIANT_THUMB);

        req = (ui_image_request_t){ 500, 500, UI_IMAGE_FIT_COVER, false };
        ctest_equal_bool(
            "cover ok",
            ui_image_compute_target(&req, 4000, 3000, 1.f, &tw, &th, &kind),
            true);
        ctest_equal_int("cover width", tw, 768);
        ctest_equal_int("cover height", th, 576);

        req = (ui_image_request_t){ 300, 200, UI_IMAGE_FIT_FILL, false };
        ctest_equal_bool(
            "fill ok",
            ui_image_compute_target(&req, 4000, 3000, 1.f, &tw, &th, &kind),
            true);
        ctest_equal_int("fill width", tw, 384);
        ctest_equal_int("fill height", th, 288);

        req = (ui_image_request_t){ 0, 0, UI_IMAGE_FIT_CONTAIN, false };
        ctest_equal_bool(
            "natural ok",
            ui_image_compute_target(&req, 4000, 3000, 1.f, &tw, &th, &kind),
            true);
        ctest_equal_int("natural caps at 2560", tw, 2560);
        ctest_equal_int("natural height", th, 1920);

        req = (ui_image_request_t){ 0, 0, UI_IMAGE_FIT_CONTAIN, true };
        ctest_equal_bool(
            "full ok",
            ui_image_compute_target(&req, 4000, 3000, 1.f, &tw, &th, &kind),
            true);
        ctest_equal_int("full width", tw, 4000);
        ctest_equal_int("full height", th, 3000);
        ctest_equal_int("full kind", (int)kind, UI_IMAGE_VARIANT_FULL);

        req = (ui_image_request_t){ 100, 80, UI_IMAGE_FIT_CONTAIN, false };
        ctest_equal_bool(
            "small no upscale",
            ui_image_compute_target(&req, 91, 69, 1.f, &tw, &th, &kind), true);
        ctest_equal_int("small width", tw, 91);
        ctest_equal_int("small height", th, 69);

        /* Huge sources must never escape the thumbnail bound. */
        req = (ui_image_request_t){ 120000, 100, UI_IMAGE_FIT_FILL, false };
        ctest_equal_bool(
            "huge fill ok",
            ui_image_compute_target(&req, 120000, 100, 1.f, &tw, &th, &kind),
            true);
        ctest_equal_int("huge fill bounded width", tw, 2560);
        ctest_equal_int("huge fill bounded height", th, 2);
        ctest_equal_int("huge fill kind", (int)kind, UI_IMAGE_VARIANT_THUMB);

        req = (ui_image_request_t){ 0, 0, UI_IMAGE_FIT_CONTAIN, false };
        ctest_equal_bool(
            "natural huge bounded",
            ui_image_compute_target(&req, 120000, 100, 1.f, &tw, &th, &kind),
            true);
        ctest_equal_bool("natural huge width <= 2560", tw <= 2560, true);

        /* FULL requests over the pixel budget are rejected, not clamped. */
        req = (ui_image_request_t){ 0, 0, UI_IMAGE_FIT_CONTAIN, true };
        ctest_equal_bool(
            "full over 100mp rejected",
            ui_image_compute_target(&req, 20000, 20000, 1.f, &tw, &th, &kind),
            false);
        ctest_equal_bool(
            "full axis over 100000 rejected",
            ui_image_compute_target(&req, 120000, 100, 1.f, &tw, &th, &kind),
            false);
        ctest_equal_bool(
            "full within budget accepted",
            ui_image_compute_target(&req, 4000, 3000, 1.f, &tw, &th, &kind),
            true);
}
