/*
 * lib/pandagl/tests/test_image_reader.c
 *
 * Copyright (c) 2023-2026, Liu Chao <hello@lcui.dev> All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * This file is part of LCUI, distributed under the MIT License found
 * in the LICENSE.TXT file in the root directory of this source tree.
 */

#include <stdio.h>
#include <stdlib.h>
#include <pandagl.h>
#include <yutil.h>
#include <ctest.h>

void test_pandagl_image_reader(void)
{
        pd_canvas_t img;
        int i;
        char file[256], *formats[] = { "png", "bmp", "jpg" };

        for (i = 0; i < 3; ++i) {
                pd_canvas_init(&img);
                snprintf(file, 255, "test_image_reader.%s", formats[i]);
                logger_debug("image file: %s\n", file);
                ctest_equal_int("should read image from file successfully",
                                pd_read_image_from_file(file, &img), 0);
                ctest_equal_int("should have correct image width", img.width,
                                91);
                ctest_equal_int("should have correct image height", img.height,
                                69);
                pd_canvas_destroy(&img);
        }
}

static size_t read_fixture(const char *filename, unsigned char **data)
{
        FILE *fp;
        long size;
        size_t count;

        *data = NULL;
        fp = fopen(filename, "rb");
        if (!fp) {
                return 0;
        }
        fseek(fp, 0, SEEK_END);
        size = ftell(fp);
        rewind(fp);
        if (size <= 0) {
                fclose(fp);
                return 0;
        }
        *data = malloc((size_t)size);
        if (!*data) {
                fclose(fp);
                return 0;
        }
        count = fread(*data, 1, (size_t)size, fp);
        fclose(fp);
        return count;
}

void test_pandagl_image_memory_reader(void)
{
        pd_canvas_t img;
        pd_image_reader_t *reader;
        unsigned char *data = NULL;
        size_t size;

        size = read_fixture("test_image_reader.png", &data);
        ctest_equal_bool("should load fixture into memory", size > 0, true);
        reader = pd_image_reader_create_from_memory(data, size);
        ctest_equal_bool("should create image reader from memory",
                         reader != NULL, true);
        ctest_equal_int("should detect PNG from memory",
                        pd_image_reader_read_header(reader), PD_OK);
        pd_canvas_init(&img);
        ctest_equal_int("should decode PNG from memory",
                        pd_image_reader_read_data(reader, &img), PD_OK);
        ctest_equal_int("should have fixture width", (int)img.width, 91);
        ctest_equal_int("should have fixture height", (int)img.height, 69);
        pd_canvas_destroy(&img);
        pd_image_reader_destroy(reader);
        free(data);

        ctest_equal_bool("should reject empty memory reader",
                         pd_image_reader_create_from_memory(NULL, 0) == NULL,
                         true);
}

void test_pandagl_image_target_size(void)
{
        const char *files[] = { "test_image_reader.png",
                                "test_image_reader.bmp",
                                "test_image_reader.jpg" };
        int i;

        for (i = 0; i < 3; ++i) {
                pd_canvas_t out;
                pd_image_reader_t *reader =
                    pd_image_reader_create_from_file(files[i]);

                ctest_equal_bool("target reader created", reader != NULL, true);
                ctest_equal_int("target header",
                                pd_image_reader_read_header(reader), PD_OK);
                ctest_equal_int("target source width", reader->header.width,
                                91);
                ctest_equal_int("target source height", reader->header.height,
                                69);
                pd_image_reader_set_target_size(reader, 40, 30);
                pd_canvas_init(&out);
                ctest_equal_int("target read",
                                pd_image_reader_read_data(reader, &out), PD_OK);
                ctest_equal_int("target output width", out.width, 40);
                ctest_equal_int("target output height", out.height, 30);
                pd_canvas_destroy(&out);
                pd_image_reader_destroy(reader);
        }
}

void test_pandagl_image_large_header_target(void)
{
        pd_canvas_t out;
        pd_error_t err;
        pd_image_reader_t *reader =
            pd_image_reader_create_from_file("test_image_reader.bmp");

        ctest_equal_bool("large header reader created", reader != NULL, true);
        ctest_equal_int("large header read",
                        pd_image_reader_read_header(reader), PD_OK);
        /* Claim a 150 MP source while only decoding a 128x96 target. */
        reader->header.width = 20000;
        reader->header.height = 7500;
        pd_image_reader_set_max_pixels(reader, 20000);
        pd_image_reader_set_target_size(reader, 128, 96);
        pd_canvas_init(&out);
        err = pd_image_reader_read_data(reader, &out);
        ctest_equal_bool("target decode ignores source pixel budget",
                         err != PD_ERROR_IMAGE_TOO_LARGE, true);
        ctest_equal_bool("target decode bounded width", out.width <= 128, true);
        ctest_equal_bool("target decode bounded height", out.height <= 96,
                         true);
        pd_canvas_destroy(&out);
        pd_image_reader_destroy(reader);
}

void test_pandagl_image_max_pixels(void)
{
        pd_canvas_t out;
        pd_image_reader_t *reader =
            pd_image_reader_create_from_file("test_image_reader.png");

        ctest_equal_int("max pixels header",
                        pd_image_reader_read_header(reader), PD_OK);
        pd_image_reader_set_max_pixels(reader, 1);
        pd_canvas_init(&out);
        ctest_equal_int("max pixels rejected",
                        pd_image_reader_read_data(reader, &out),
                        PD_ERROR_IMAGE_TOO_LARGE);
        pd_canvas_destroy(&out);
        pd_image_reader_destroy(reader);
}
