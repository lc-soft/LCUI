/*
 * lib/pandagl/src/image/reader.c: -- Image read operations set
 *
 * Copyright (c) 2018-2026, Liu chao <lc-soft@live.cn> All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * This file is part of LCUI, distributed under the MIT License found
 * in the LICENSE.TXT file in the root directory of this source tree.
 */

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <pandagl.h>
#include "bmp_private.h"
#include "png_private.h"
#include "jpeg_private.h"

#define PD_MAX_CUSTOM_READERS 8

static const pd_image_reader_ops_t *pd_custom_readers[PD_MAX_CUSTOM_READERS];
static int pd_custom_reader_count;

#ifdef PANDAGL_HAS_LIBPNG
static bool pd_image_probe_png(pd_file_reader_t *fr)
{
        unsigned char b[8];

        pd_file_reader_rewind(fr);
        if (pd_file_reader_read(fr, b, sizeof(b)) != sizeof(b)) {
                pd_file_reader_rewind(fr);
                return false;
        }
        pd_file_reader_rewind(fr);
        return b[0] == 0x89 && b[1] == 'P' && b[2] == 'N' && b[3] == 'G';
}
#endif

#ifdef PANDAGL_HAS_LIBJPEG
static bool pd_image_probe_jpeg(pd_file_reader_t *fr)
{
        unsigned char b[2];

        pd_file_reader_rewind(fr);
        if (pd_file_reader_read(fr, b, sizeof(b)) != sizeof(b)) {
                pd_file_reader_rewind(fr);
                return false;
        }
        pd_file_reader_rewind(fr);
        return b[0] == 0xFF && b[1] == 0xD8;
}
#endif

static bool pd_image_probe_bmp(pd_file_reader_t *fr)
{
        unsigned char b[2];

        pd_file_reader_rewind(fr);
        if (pd_file_reader_read(fr, b, sizeof(b)) != sizeof(b)) {
                pd_file_reader_rewind(fr);
                return false;
        }
        pd_file_reader_rewind(fr);
        return b[0] == 'B' && b[1] == 'M';
}

#ifdef PANDAGL_HAS_LIBPNG
static const pd_image_reader_ops_t pd_png_ops = { "png",
                                                  PD_PNG_READER,
                                                  pd_image_probe_png,
                                                  pd_png_reader_create,
                                                  pd_png_reader_destroy,
                                                  pd_png_reader_jmpbuf,
                                                  pd_png_reader_read_header,
                                                  pd_png_reader_start,
                                                  pd_png_reader_read_row,
                                                  pd_png_reader_finish };
#endif

#ifdef PANDAGL_HAS_LIBJPEG
static const pd_image_reader_ops_t pd_jpeg_ops = { "jpeg",
                                                   PD_JPEG_READER,
                                                   pd_image_probe_jpeg,
                                                   pd_jpeg_reader_create,
                                                   pd_jpeg_reader_destroy,
                                                   pd_jpeg_reader_jmpbuf,
                                                   pd_jpeg_reader_read_header,
                                                   pd_jpeg_reader_start,
                                                   pd_jpeg_reader_read_row,
                                                   pd_jpeg_reader_finish };
#endif

static const pd_image_reader_ops_t pd_bmp_ops = { "bmp",
                                                  PD_BMP_READER,
                                                  pd_image_probe_bmp,
                                                  pd_bmp_reader_create,
                                                  pd_bmp_reader_destroy,
                                                  pd_bmp_reader_jmpbuf,
                                                  pd_bmp_reader_read_header,
                                                  pd_bmp_reader_start,
                                                  pd_bmp_reader_read_row,
                                                  pd_bmp_reader_finish };

static const pd_image_reader_ops_t *pd_image_builtin_ops[] = {
#ifdef PANDAGL_HAS_LIBPNG
        &pd_png_ops,
#endif
#ifdef PANDAGL_HAS_LIBJPEG
        &pd_jpeg_ops,
#endif
        &pd_bmp_ops,
};

#define PD_BUILTIN_READER_COUNT \
        (sizeof(pd_image_builtin_ops) / sizeof(pd_image_builtin_ops[0]))

void pd_image_reader_register_ops(const pd_image_reader_ops_t *ops)
{
        if (!ops || pd_custom_reader_count >= PD_MAX_CUSTOM_READERS) {
                return;
        }
        pd_custom_readers[pd_custom_reader_count++] = ops;
}

static pd_image_reader_type_t pd_image_reader_detect_suffix(
    const char *filename)
{
        int i;
        const char *suffix = NULL;

        for (i = 0; filename[i]; ++i) {
                if (filename[i] == '.') {
                        suffix = filename + i;
                }
        }
        if (!suffix) {
                return PD_UNKNOWN_READER;
        }
        if (strstr(suffix, ".png")) {
                return PD_PNG_READER;
        }
        if (strstr(suffix, ".jpeg") || strstr(suffix, ".jpg")) {
                return PD_JPEG_READER;
        }
        if (strstr(suffix, ".bmp")) {
                return PD_BMP_READER;
        }
        return PD_UNKNOWN_READER;
}

static const pd_image_reader_ops_t *pd_image_reader_get_ops(
    pd_image_reader_t *reader)
{
        size_t i;

        if (reader->ops) {
                return reader->ops;
        }
        for (i = 0; i < PD_BUILTIN_READER_COUNT; ++i) {
                if (pd_image_builtin_ops[i]->type == reader->type) {
                        return pd_image_builtin_ops[i];
                }
        }
        return NULL;
}

static const pd_image_reader_ops_t *pd_image_reader_find_ops(
    pd_image_reader_t *reader)
{
        size_t i;
        int j;

        for (i = 0; i < PD_BUILTIN_READER_COUNT; ++i) {
                if (pd_image_builtin_ops[i]->probe(reader->file_reader)) {
                        return pd_image_builtin_ops[i];
                }
        }
        for (j = 0; j < pd_custom_reader_count; ++j) {
                const pd_image_reader_ops_t *ops = pd_custom_readers[j];
                if (ops->probe && ops->probe(reader->file_reader)) {
                        return ops;
                }
        }
        return NULL;
}

pd_image_reader_t *pd_image_reader_create(void)
{
        pd_image_reader_t *reader = calloc(1, sizeof(pd_image_reader_t));
        reader->passes = 1;
        reader->max_pixels = 100 * 1024 * 1024;
        return reader;
}

pd_image_reader_t *pd_image_reader_create_from_file(const char *filename)
{
        pd_image_reader_t *reader;
        pd_file_reader_t *file_reader;

        file_reader = pd_file_reader_create_from_file(filename);
        if (!file_reader) {
                return NULL;
        }
        reader = pd_image_reader_create();
        reader->type = pd_image_reader_detect_suffix(filename);
        reader->file_reader = file_reader;
        reader->ops = pd_image_reader_get_ops(reader);
        if (!reader->ops) {
                const pd_image_reader_ops_t *ops =
                    pd_image_reader_find_ops(reader);
                if (ops) {
                        reader->ops = ops;
                        reader->type = ops->type;
                }
        }
        return reader;
}

pd_image_reader_t *pd_image_reader_create_from_memory(const void *data,
                                                      size_t size)
{
        pd_image_reader_t *reader;
        pd_file_reader_t *file_reader;

        file_reader = pd_file_reader_create_from_memory(data, size);
        if (!file_reader) {
                return NULL;
        }
        reader = pd_image_reader_create();
        if (!reader) {
                pd_file_reader_destroy(file_reader);
                return NULL;
        }
        reader->file_reader = file_reader;
        return reader;
}

void pd_image_reader_destroy(pd_image_reader_t *reader)
{
        const pd_image_reader_ops_t *ops = pd_image_reader_get_ops(reader);

        if (reader->reader_data && ops) {
                ops->destroy(reader);
        }
        pd_file_reader_destroy(reader->file_reader);
        reader->type = PD_UNKNOWN_READER;
        reader->header.type = PD_UNKNOWN_IMAGE;
        reader->reader_data = NULL;
        reader->file_reader = NULL;
        reader->ops = NULL;
        free(reader);
}

void pd_image_reader_set_target_size(pd_image_reader_t *reader, int width,
                                     int height)
{
        reader->target.width = width;
        reader->target.height = height;
        reader->target.allow_upscale = false;
        reader->has_target = width > 0 && height > 0;
}

void pd_image_reader_set_max_pixels(pd_image_reader_t *reader,
                                    size_t max_pixels)
{
        reader->max_pixels = max_pixels;
}

static pd_error_t pd_image_reader_try_read_header(
    pd_image_reader_t *reader, const pd_image_reader_ops_t *ops)
{
        pd_error_t err;

        if (!ops) {
                return PD_ERROR_IMAGE_HEADER_INVALID;
        }
        reader->ops = ops;
        reader->type = ops->type;
        ops->create(reader);
        err = ops->read_header(reader);
        if (err != PD_OK) {
                ops->destroy(reader);
                reader->reader_data = NULL;
        }
        return err;
}

pd_error_t pd_image_reader_read_header(pd_image_reader_t *reader)
{
        pd_error_t err;
        size_t i;

        if (reader->reader_data) {
                return pd_image_reader_get_ops(reader)->read_header(reader);
        }
        if (reader->ops) {
                err = pd_image_reader_try_read_header(reader, reader->ops);
                if (err == PD_OK) {
                        return PD_OK;
                }
                reader->ops = NULL;
        }
        for (i = 0; i < PD_BUILTIN_READER_COUNT; ++i) {
                pd_file_reader_rewind(reader->file_reader);
                err = pd_image_reader_try_read_header(reader,
                                                      pd_image_builtin_ops[i]);
                if (err == PD_OK) {
                        return PD_OK;
                }
        }
        reader->type = PD_UNKNOWN_READER;
        return PD_ERROR_IMAGE_TYPE_INCORRECT;
}

pd_error_t pd_image_reader_create_buffer(pd_image_reader_t *reader,
                                         pd_canvas_t *out)
{
        int width = reader->header.width;
        int height = reader->header.height;

        switch (reader->header.color_type) {
        case PD_COLOR_TYPE_ARGB:
                out->color_type = PD_COLOR_TYPE_ARGB;
                break;
        case PD_COLOR_TYPE_RGB:
                out->color_type = PD_COLOR_TYPE_RGB;
                break;
        default:
                return PD_ERROR_IMAGE_DATA_NOT_SUPPORTED;
        }
        if (reader->has_target && reader->target.width > 0 &&
            reader->target.height > 0) {
                width = reader->target.width;
                height = reader->target.height;
        }
        return pd_canvas_create(out, width, height);
}

jmp_buf *pd_image_reader_jmpbuf(pd_image_reader_t *reader)
{
        return pd_image_reader_get_ops(reader)->jmpbuf(reader);
}

void pd_image_reader_start(pd_image_reader_t *reader)
{
        pd_image_reader_get_ops(reader)->start(reader);
        if (reader->decoded_width < 1) {
                reader->decoded_width = reader->header.width;
        }
        if (reader->decoded_height < 1) {
                reader->decoded_height = reader->header.height;
        }
}

void pd_image_reader_finish(pd_image_reader_t *reader)
{
        pd_image_reader_get_ops(reader)->finish(reader);
}

void pd_image_reader_read_row(pd_image_reader_t *reader, pd_canvas_t *data)
{
        pd_image_reader_get_ops(reader)->read_row(reader, data);
        reader->read_row_index++;
}

static void pd_image_resize_row(const unsigned char *srcp, pd_canvas_t *dst,
                                int dst_y, int target_w, int target_h,
                                int src_w, int src_h, unsigned int *acc,
                                unsigned int rows)
{
        int x, c, sx0, sx1, n;
        unsigned char *dstp = dst->bytes + dst_y * dst->bytes_per_row;
        int bpp = dst->bytes_per_pixel;

        (void)dstp;
        (void)src_h;
        for (x = 0; x < target_w; ++x) {
                sx0 = (int)((long long)x * src_w / target_w);
                sx1 = (int)((long long)(x + 1) * src_w / target_w);
                if (sx1 <= sx0) {
                        sx1 = sx0 + 1;
                }
                n = sx1 - sx0;
                for (c = 0; c < bpp; ++c) {
                        unsigned int sum = 0;
                        int sx;

                        for (sx = sx0; sx < sx1; ++sx) {
                                sum += srcp[sx * bpp + c];
                        }
                        acc[x * bpp + c] += (sum + n / 2) / n;
                }
        }
        (void)rows;
}

static void pd_image_flush_row(pd_canvas_t *dst, int y, int target_w,
                               const unsigned int *acc, unsigned int rows)
{
        int x, c;
        unsigned char *p = dst->bytes + y * dst->bytes_per_row;
        int bpp = dst->bytes_per_pixel;

        if (rows < 1) {
                rows = 1;
        }
        for (x = 0; x < target_w; ++x) {
                for (c = 0; c < bpp; ++c) {
                        p[x * bpp + c] =
                            (unsigned char)((acc[x * bpp + c] + rows / 2) /
                                            rows);
                }
        }
}

static pd_error_t pd_image_resize_canvas(const pd_canvas_t *src,
                                         pd_canvas_t *out, int target_w,
                                         int target_h)
{
        int y, ty = -1;
        unsigned int rows = 0;
        unsigned int *acc;
        int bpp = src->bytes_per_pixel;

        /* The caller may pass a preallocated target canvas; release its
         * buffer before replacing it with the resized output. */
        pd_canvas_destroy(out);
        pd_canvas_init(out);
        out->color_type = src->color_type;
        if (pd_canvas_create(out, target_w, target_h) != 0) {
                return PD_ERROR_IMAGE_DATA_NOT_SUPPORTED;
        }
        acc = calloc((size_t)target_w * bpp, sizeof(unsigned int));
        if (!acc) {
                pd_canvas_destroy(out);
                return PD_ERROR_IMAGE_DATA_NOT_SUPPORTED;
        }
        for (y = 0; y < (int)src->height; ++y) {
                int next_ty = (int)((long long)y * target_h / (int)src->height);

                if (next_ty != ty) {
                        if (ty >= 0) {
                                pd_image_flush_row(out, ty, target_w, acc,
                                                   rows);
                                memset(acc, 0,
                                       (size_t)target_w * bpp *
                                           sizeof(unsigned int));
                                rows = 0;
                        }
                        ty = next_ty;
                }
                pd_image_resize_row(src->bytes + y * src->bytes_per_row, out,
                                    ty, target_w, target_h, (int)src->width,
                                    (int)src->height, acc, rows);
                rows++;
        }
        if (ty >= 0) {
                pd_image_flush_row(out, ty, target_w, acc, rows);
        }
        free(acc);
        return PD_OK;
}

static pd_error_t pd_image_reader_read_data_target(pd_image_reader_t *reader,
                                                   pd_canvas_t *out)
{
        pd_canvas_t row;
        unsigned int *acc = NULL;
        int target_w, target_h, y, ty = -1;
        unsigned int rows = 0;
        const pd_image_reader_ops_t *ops = pd_image_reader_get_ops(reader);

        target_w = reader->has_target ? reader->target.width
                                      : (int)reader->decoded_width;
        target_h = reader->has_target ? reader->target.height
                                      : (int)reader->decoded_height;
        if (target_w > (int)reader->decoded_width &&
            !reader->target.allow_upscale) {
                target_w = (int)reader->decoded_width;
                target_h =
                    (int)((float)reader->decoded_height * (float)target_w /
                              (float)reader->decoded_width +
                          0.5f);
        }
        if (target_w < 1) {
                target_w = 1;
        }
        if (target_h < 1) {
                target_h = 1;
        }
        if ((size_t)target_w * (size_t)target_h > reader->max_pixels) {
                return PD_ERROR_IMAGE_TOO_LARGE;
        }
        if (pd_image_reader_create_buffer(reader, out) != PD_OK) {
                return PD_ERROR_IMAGE_DATA_NOT_SUPPORTED;
        }
        if (out->width != target_w || out->height != target_h) {
                pd_canvas_destroy(out);
                if (pd_canvas_create(out, target_w, target_h) != 0) {
                        return PD_ERROR_IMAGE_DATA_NOT_SUPPORTED;
                }
        }
        acc = calloc((size_t)target_w * out->bytes_per_pixel,
                     sizeof(unsigned int));
        if (!acc) {
                return PD_ERROR_IMAGE_DATA_NOT_SUPPORTED;
        }
        pd_canvas_init(&row);
        row.color_type = out->color_type;
        if (pd_canvas_create(&row, (int)reader->decoded_width, 1) != 0) {
                free(acc);
                return PD_ERROR_IMAGE_DATA_NOT_SUPPORTED;
        }
        for (y = 0; y < (int)reader->decoded_height; ++y) {
                int next_ty = (int)((long long)y * target_h /
                                    (int)reader->decoded_height);

                reader->read_row_index = (unsigned)y;
                reader->row_buffer = true;
                ops->read_row(reader, &row);
                if (next_ty != ty) {
                        if (ty >= 0) {
                                pd_image_flush_row(out, ty, target_w, acc,
                                                   rows);
                                memset(acc, 0,
                                       (size_t)target_w * out->bytes_per_pixel *
                                           sizeof(unsigned int));
                                rows = 0;
                        }
                        ty = next_ty;
                }
                pd_image_resize_row(row.bytes, out, ty, target_w, target_h,
                                    (int)reader->decoded_width,
                                    (int)reader->decoded_height, acc, rows);
                rows++;
        }
        if (ty >= 0) {
                pd_image_flush_row(out, ty, target_w, acc, rows);
        }
        pd_canvas_destroy(&row);
        free(acc);
        reader->row_buffer = false;
        return PD_OK;
}

pd_error_t pd_image_reader_read_data(pd_image_reader_t *reader,
                                     pd_canvas_t *out)
{
        const pd_image_reader_ops_t *ops = pd_image_reader_get_ops(reader);

        if (!ops) {
                return PD_ERROR_IMAGE_TYPE_INCORRECT;
        }
        /* A targeted decode streams one source row at a time, so only the
         * decoded target needs to respect max_pixels. Full-size decodes (and
         * the interlaced fallback below) still allocate the whole source. */
        if (!reader->has_target &&
            (size_t)reader->header.width * (size_t)reader->header.height >
                reader->max_pixels) {
                return PD_ERROR_IMAGE_TOO_LARGE;
        }
        if (reader->has_target) {
                pd_error_t err;

                if (setjmp(*pd_image_reader_jmpbuf(reader))) {
                        return PD_ERROR_IMAGE_READING;
                }
                reader->decoded_width = reader->header.width;
                reader->decoded_height = reader->header.height;
                ops->start(reader);
                if (reader->passes > 1) {
                        /* interlaced images need all passes before resizing */
                        pd_canvas_t src;
                        unsigned pass, y;
                        int tw = reader->target.width;
                        int th = reader->target.height;

                        if ((size_t)reader->decoded_width *
                                (size_t)reader->decoded_height >
                            reader->max_pixels) {
                                return PD_ERROR_IMAGE_TOO_LARGE;
                        }

                        pd_canvas_init(&src);
                        src.color_type =
                            reader->header.color_type == PD_COLOR_TYPE_ARGB
                                ? PD_COLOR_TYPE_ARGB
                                : PD_COLOR_TYPE_RGB;
                        if (pd_canvas_create(&src, reader->decoded_width,
                                             reader->decoded_height) != 0) {
                                return PD_ERROR_IMAGE_DATA_NOT_SUPPORTED;
                        }
                        for (pass = 0; pass < reader->passes; ++pass) {
                                reader->read_row_index = 0;
                                for (y = 0; y < reader->decoded_height; ++y) {
                                        reader->read_row_index = y;
                                        ops->read_row(reader, &src);
                                }
                        }
                        ops->finish(reader);
                        if (tw > (int)reader->decoded_width &&
                            !reader->target.allow_upscale) {
                                tw = (int)reader->decoded_width;
                                th = (int)((float)reader->decoded_height *
                                               (float)tw /
                                               (float)reader->decoded_width +
                                           0.5f);
                        }
                        if ((size_t)tw * (size_t)th > reader->max_pixels) {
                                pd_canvas_destroy(&src);
                                return PD_ERROR_IMAGE_TOO_LARGE;
                        }
                        err = pd_image_resize_canvas(&src, out, tw, th);
                        pd_canvas_destroy(&src);
                        return err;
                }
                err = pd_image_reader_read_data_target(reader, out);
                ops->finish(reader);
                return err;
        }
        if (setjmp(*pd_image_reader_jmpbuf(reader))) {
                return PD_ERROR_IMAGE_READING;
        }
        if (pd_image_reader_create_buffer(reader, out) != PD_OK) {
                return PD_ERROR_IMAGE_DATA_NOT_SUPPORTED;
        }
        pd_image_reader_start(reader);
        for (reader->pass = 0; reader->pass < reader->passes; ++reader->pass) {
                reader->read_row_index = 0;
                while (reader->read_row_index < reader->header.height) {
                        pd_image_reader_read_row(reader, out);
                }
        }
        pd_image_reader_finish(reader);
        return PD_OK;
}

pd_error_t pd_read_image_from_file(const char *filepath, pd_canvas_t *out)
{
        pd_error_t err;
        pd_image_reader_t *reader;

        reader = pd_image_reader_create_from_file(filepath);
        if (!reader) {
                return PD_ERROR_NOT_FOUND;
        }
        err = pd_image_reader_read_header(reader);
        if (err == PD_OK) {
                err = pd_image_reader_read_data(reader, out);
        }
        pd_image_reader_destroy(reader);
        return err;
}
