/*
 * lib/pandagl/src/canvas.c
 *
 * Copyright (c) 2023-2026, Liu Chao <hello@lcui.dev> All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * This file is part of LCUI, distributed under the MIT License found
 * in the LICENSE.TXT file in the root directory of this source tree.
 */

#include <pandagl.h>

void pd_canvas_init(pd_canvas_t *canvas)
{
        canvas->quote.is_valid = false;
        canvas->quote.source = NULL;
        canvas->quote.top = 0;
        canvas->quote.left = 0;
        canvas->color_type = PD_COLOR_TYPE_RGB;
        canvas->bytes = NULL;
        canvas->opacity = 1.0;
        canvas->mem_size = 0;
        canvas->width = 0;
        canvas->height = 0;
        canvas->bytes_per_pixel = 3;
        canvas->bytes_per_row = 0;
}

bool pd_canvas_is_valid(const pd_canvas_t *canvas)
{
        if (!canvas) {
                return false;
        }
        if (canvas->quote.is_valid) {
                return canvas->quote.source &&
                       canvas->quote.source->width > 0 &&
                       canvas->quote.source->height > 0;
        }
        return canvas->bytes && canvas->height > 0 && canvas->width > 0;
}

int pd_canvas_quote(pd_canvas_t *self, pd_canvas_t *source,
                    const pd_rect_t *rect)
{
        pd_rect_t quote_rect;
        if (!rect) {
                quote_rect.x = 0;
                quote_rect.y = 0;
                quote_rect.width = source->width;
                quote_rect.height = source->height;
        } else {
                quote_rect = *rect;
        }
        pd_rect_correct(&quote_rect, source->width, source->height);
        /* 如果引用源本身已经引用了另一个源 */
        if (source->quote.is_valid) {
                quote_rect.x += source->quote.left;
                quote_rect.y += source->quote.top;
                source = source->quote.source;
        }
        if (quote_rect.width <= 0 || quote_rect.height <= 0) {
                self->width = 0;
                self->height = 0;
                self->opacity = 1.0;
                self->quote.left = 0;
                self->quote.top = 0;
                self->bytes = NULL;
                self->quote.source = NULL;
                self->quote.is_valid = false;
                return -1;
        }
        self->opacity = 1.0;
        self->bytes = NULL;
        self->mem_size = 0;
        self->width = quote_rect.width;
        self->height = quote_rect.height;
        self->color_type = source->color_type;
        self->bytes_per_pixel = source->bytes_per_pixel;
        self->bytes_per_row = source->bytes_per_row;
        self->quote.is_valid = true;
        self->quote.source = source;
        self->quote.left = quote_rect.x;
        self->quote.top = quote_rect.y;
        return 0;
}

void pd_canvas_get_quote_rect(const pd_canvas_t *canvas, pd_rect_t *rect)
{
        if (canvas->quote.is_valid) {
                rect->x = canvas->quote.left;
                rect->y = canvas->quote.top;
        } else {
                rect->x = 0;
                rect->y = 0;
        }
        rect->width = canvas->width;
        rect->height = canvas->height;
}

void pd_canvas_destroy(pd_canvas_t *canvas)
{
        /* 解除引用 */
        if (canvas && canvas->quote.is_valid) {
                canvas->quote.source = NULL;
                canvas->quote.is_valid = false;
                return;
        }
        if (canvas->bytes) {
                free(canvas->bytes);
                canvas->bytes = NULL;
        }
        canvas->width = 0;
        canvas->height = 0;
        canvas->mem_size = 0;
}

int pd_canvas_create(pd_canvas_t *canvas, unsigned width, unsigned height)
{
        size_t size;
        if (width > 100000 || height > 100000) {
                logger_error("canvas size is too large!");
                abort();
        }
        if (width < 1 || height < 1) {
                pd_canvas_destroy(canvas);
                return -1;
        }
        canvas->bytes_per_pixel = pd_get_pixel_size(canvas->color_type);
        canvas->bytes_per_row =
            pd_get_pixel_row_size(canvas->color_type, width);
        size = canvas->bytes_per_row * height;
        if (pd_canvas_is_valid(canvas)) {
                /* 如果现有图形尺寸大于要创建的图形的尺寸，直接改尺寸即可 */
                if (canvas->mem_size >= size) {
                        memset(canvas->bytes, 0, canvas->mem_size);
                        canvas->width = width;
                        canvas->height = height;
                        return 0;
                }
                pd_canvas_destroy(canvas);
        }
        canvas->mem_size = size;
        canvas->bytes = calloc(1, size);
        if (!canvas->bytes) {
                canvas->width = 0;
                canvas->height = 0;
                return -2;
        }
        canvas->width = width;
        canvas->height = height;
        return 0;
}

static void pd_canvas_direct_replace(pd_canvas_t *des, pd_rect_t des_rect,
                                     const pd_canvas_t *src, int src_x,
                                     int src_y)
{
        int y;
        uint8_t *byte_row_des, *byte_row_src;

        byte_row_src = pd_canvas_pixel_at(src, src_x, src_y);
        byte_row_des = pd_canvas_pixel_at(des, des_rect.x, des_rect.y);
        for (y = 0; y < des_rect.height; ++y) {
                pd_format_pixels(byte_row_src, src->color_type, byte_row_des,
                                 des->color_type, des_rect.width);
                byte_row_src += src->bytes_per_row;
                byte_row_des += des->bytes_per_row;
        }
}

int pd_canvas_begin_writing(pd_canvas_t **canvas, pd_rect_t *rect)
{
        pd_canvas_t tmp;

        if (!pd_canvas_is_valid(*canvas)) {
                return -1;
        }
        pd_canvas_quote(&tmp, *canvas, rect);
        pd_canvas_get_quote_rect(&tmp, rect);
        if (rect->width < 1 || rect->height < 1) {
                return -1;
        }
        *canvas = pd_canvas_get_quote_source(&tmp);
        return 0;
}

int pd_canvas_replace(pd_canvas_t *back, const pd_canvas_t *fore, int left,
                      int top)
{
        pd_rect_t read_rect, write_rect;

        if (!pd_canvas_is_valid(fore)) {
                return -1;
        }
        write_rect.x = left;
        write_rect.y = top;
        write_rect.width = fore->width;
        write_rect.height = fore->height;
        if (pd_canvas_begin_writing(&back, &write_rect) != 0) {
                return -1;
        }
        pd_canvas_get_quote_rect(fore, &read_rect);
        if (read_rect.width <= 0 || read_rect.height <= 0) {
                return -2;
        }
        left = read_rect.x;
        top = read_rect.y;
        fore = pd_canvas_get_quote_source_readonly(fore);
        switch (fore->color_type) {
        case PD_COLOR_TYPE_RGB888:
        case PD_COLOR_TYPE_ARGB8888:
                pd_canvas_direct_replace(back, write_rect, fore, left, top);
                return 0;
        default:
                break;
        }
        return -1;
}

int pd_canvas_set_color_type(pd_canvas_t *canvas, int color_type)
{
        pd_canvas_t tmp;

        if (canvas->color_type == color_type) {
                return -1;
        }
        pd_canvas_init(&tmp);
        pd_canvas_create(&tmp, canvas->width, canvas->height);
        if (pd_canvas_replace(&tmp, canvas, 0, 0) == 0) {
                pd_canvas_destroy(canvas);
                *canvas = tmp;
                return 0;
        }
        pd_canvas_destroy(&tmp);
        return -1;
}

int pd_canvas_cut(const pd_canvas_t *canvas, pd_rect_t rect,
                  pd_canvas_t *out_canvas)
{
        int y;
        uint8_t *src_row, *des_row;

        if (!pd_canvas_is_valid(canvas)) {
                return -2;
        }
        pd_rect_correct(&rect, canvas->width, canvas->height);
        if (rect.width <= 0 || rect.height <= 0) {
                return -3;
        }
        out_canvas->color_type = canvas->color_type;
        out_canvas->opacity = canvas->opacity;
        if (0 != pd_canvas_create(out_canvas, rect.width, rect.height)) {
                return -1;
        }
        des_row = out_canvas->bytes;
        src_row = canvas->bytes + rect.y * canvas->bytes_per_row +
                  rect.x * canvas->bytes_per_pixel;
        for (y = 0; y < rect.height; ++y) {
                memcpy(des_row, src_row, out_canvas->bytes_per_row);
                des_row += out_canvas->bytes_per_row;
                src_row += canvas->bytes_per_row;
        }
        return 0;
}

void pd_canvas_copy(pd_canvas_t *des, const pd_canvas_t *src)
{
        const pd_canvas_t *canvas;

        if (!des || !pd_canvas_is_valid(src)) {
                return;
        }
        canvas = pd_canvas_get_quote_source_readonly(src);
        des->color_type = canvas->color_type;
        /* 创建合适尺寸的Graph */
        pd_canvas_create(des, src->width, src->height);
        pd_canvas_replace(des, src, 0, 0);
        des->opacity = src->opacity;
}

/* FIXME: improve alpha blending method
 * Existing alpha blending methods are inefficient and need to be optimized
 */

static void pd_canvas_mix_argb_with_alpha(pd_canvas_t *des, pd_rect_t des_rect,
                                          const pd_canvas_t *src, int src_x,
                                          int src_y)
{
        int x, y;
        pd_color_t *px_src, *px_des;

        for (y = 0; y < des_rect.height; ++y) {
                px_src = pd_canvas_pixel_at(src, src_x, src_y + y);
                px_des = pd_canvas_pixel_at(des, des_rect.x, des_rect.y + y);
                for (x = 0; x < des_rect.width; ++x) {
                        pd_over_pixel(px_des, px_src, src->opacity);
                        ++px_src;
                        ++px_des;
                }
        }
}

static void pd_canvas_mix_argb(pd_canvas_t *dest, pd_rect_t des_rect,
                               const pd_canvas_t *src, int src_x, int src_y)
{
        int x, y;
        uint8_t a;
        pd_color_t *px_src, *px_dest;

        for (y = 0; y < des_rect.height; ++y) {
                px_src = pd_canvas_pixel_at(src, src_x, src_y + y);
                px_dest = pd_canvas_pixel_at(dest, des_rect.x, des_rect.y + y);
                if (src->opacity < 1.0) {
                        for (x = 0; x < des_rect.width; ++x) {
                                a = (uint8_t)(px_src->a * src->opacity);
                                if (a > 0) {
                                        pd_blend_pixel(px_dest, px_src, a);
                                }
                                ++px_src;
                                ++px_dest;
                        }
                        continue;
                }
                for (x = 0; x < des_rect.width; ++x) {
                        if (px_src->a > 0) {
                                pd_blend_pixel(px_dest, px_src, px_src->a);
                        }
                        ++px_src;
                        ++px_dest;
                }
        }
}

static void pd_canvas_mix_argb2rgb(pd_canvas_t *des, pd_rect_t des_rect,
                                   const pd_canvas_t *src, int src_x, int src_y)
{
        int x, y;
        uint8_t a;
        pd_color_t *px, *px_row;
        uint8_t *rowbytep, *bytep;

        /* 计算并保存第一行的首个像素的位置 */
        px_row = pd_canvas_pixel_at(src, src_x, src_y);
        rowbytep = pd_canvas_pixel_at(des, des_rect.x, des_rect.y);
        if (src->opacity < 1.0) {
                goto mix_with_opacity;
        }
        for (y = 0; y < des_rect.height; ++y) {
                px = px_row;
                bytep = rowbytep;
                for (x = 0; x < des_rect.width; ++x, ++px) {
                        if (px->a == 0) {
                                bytep += 3;
                                continue;
                        }
                        *bytep = _pd_alpha_blend(*bytep, px->b, px->a);
                        ++bytep;
                        *bytep = _pd_alpha_blend(*bytep, px->g, px->a);
                        ++bytep;
                        *bytep = _pd_alpha_blend(*bytep, px->r, px->a);
                        ++bytep;
                }
                rowbytep += des->bytes_per_row;
                px_row += src->width;
        }
        return;

mix_with_opacity:
        for (y = 0; y < des_rect.height; ++y) {
                px = px_row;
                bytep = rowbytep;
                for (x = 0; x < des_rect.width; ++x, ++px) {
                        a = (uint8_t)(px->a * src->opacity);
                        if (a == 0) {
                                bytep += 3;
                                continue;
                        }
                        *bytep = _pd_alpha_blend(*bytep, px->b, a);
                        ++bytep;
                        *bytep = _pd_alpha_blend(*bytep, px->g, a);
                        ++bytep;
                        *bytep = _pd_alpha_blend(*bytep, px->r, a);
                        ++bytep;
                }
                rowbytep += des->bytes_per_row;
                px_row += src->width;
        }
}

int pd_canvas_mix(pd_canvas_t *back, const pd_canvas_t *fore, int left, int top,
                  bool with_alpha)
{
        pd_canvas_t w_slot;
        pd_rect_t r_rect, w_rect;

        if (!pd_canvas_is_valid(back) || !pd_canvas_is_valid(fore)) {
                return -1;
        }
        w_rect.x = left;
        w_rect.y = top;
        w_rect.width = fore->width;
        w_rect.height = fore->height;
        r_rect = pd_rect_crop(&w_rect, back->width, back->height);
        w_rect.x += r_rect.x;
        w_rect.y += r_rect.y;
        w_rect.width = r_rect.width;
        w_rect.height = r_rect.height;
        pd_canvas_quote(&w_slot, back, &w_rect);
        /* 获取实际操作区域 */
        pd_canvas_get_quote_rect(&w_slot, &w_rect);
        pd_canvas_get_quote_rect(fore, &r_rect);
        if (w_rect.width <= 0 || w_rect.height <= 0 || r_rect.width <= 0 ||
            r_rect.height <= 0) {
                return -2;
        }
        top = r_rect.y;
        left = r_rect.x;
        /* 获取引用的源图像 */
        fore = pd_canvas_get_quote_source_readonly(fore);
        back = pd_canvas_get_quote_source(back);
        switch (fore->color_type) {
        case PD_COLOR_TYPE_RGB888:
                pd_canvas_direct_replace(back, w_rect, fore, left, top);
                return 0;
        case PD_COLOR_TYPE_ARGB8888:
                if (back->color_type == PD_COLOR_TYPE_RGB888) {
                        pd_canvas_mix_argb2rgb(back, w_rect, fore, left, top);
                        return 0;
                }
                if (!with_alpha) {
                        pd_canvas_mix_argb(back, w_rect, fore, left, top);
                        return 0;
                }
                pd_canvas_mix_argb_with_alpha(back, w_rect, fore, left, top);
                return 0;
        default:
                break;
        }
        return -3;
}

int pd_canvas_mask_composite(pd_canvas_t *dst, const pd_canvas_t *mask)
{
        pd_rect_t mask_rect;
        pd_rect_t overlap;
        int x, y;
        int mask_off_x, mask_off_y;
        pd_color_t dst_px, mask_px;
        pd_canvas_t *real_dst;
        const pd_canvas_t *real_mask;

        if (!pd_canvas_is_valid(dst) || !pd_canvas_is_valid(mask)) {
                return -1;
        }
        if (dst->color_type != PD_COLOR_TYPE_ARGB) {
                return -1;
        }

        overlap.x = 0;
        overlap.y = 0;
        overlap.width = dst->width < mask->width ? dst->width : mask->width;
        overlap.height =
            dst->height < mask->height ? dst->height : mask->height;
        if (overlap.width <= 0 || overlap.height <= 0) {
                return -1;
        }

        pd_canvas_get_quote_rect(mask, &mask_rect);
        mask_off_x = mask_rect.x;
        mask_off_y = mask_rect.y;
        real_mask = pd_canvas_get_quote_source_readonly(mask);

        real_dst = dst;
        if (pd_canvas_begin_writing(&real_dst, &overlap) != 0) {
                return -1;
        }

        for (y = 0; y < overlap.height; ++y) {
                for (x = 0; x < overlap.width; ++x) {
                        mask_px = pd_canvas_get_pixel(real_mask, mask_off_x + x,
                                                      mask_off_y + y);
                        dst_px = pd_canvas_get_pixel(real_dst, overlap.x + x,
                                                     overlap.y + y);
                        dst_px.a = (uint8_t)((dst_px.a * mask_px.a) / 255);
                        pd_canvas_set_pixel(real_dst, overlap.x + x,
                                            overlap.y + y, dst_px);
                }
        }

        return 0;
}

int pd_canvas_fill_rect(pd_canvas_t *canvas, pd_color_t color, pd_rect_t rect)
{
        int x, y;
        unsigned char *p;

        if (color.a == 0) {
                return 0;
        }
        if (color.a == 255) {
                return pd_canvas_clear_rect(canvas, color, rect);
        }
        if (pd_canvas_begin_writing(&canvas, &rect) != 0) {
                return -1;
        }
        for (y = 0; y < rect.height; ++y) {
                p = pd_canvas_pixel_at(canvas, rect.x, rect.y + y);
                if (canvas->color_type == PD_COLOR_TYPE_ARGB8888) {
                        for (x = 0; x < rect.width; ++x, p += 4) {
                                pd_over_pixel((pd_color_t *)p, &color, 1.0);
                        }
                } else {
                        for (x = 0; x < rect.width; ++x) {
                                p[0] = _pd_alpha_blend(p[0], color.b, color.a);
                                p[1] = _pd_alpha_blend(p[1], color.g, color.a);
                                p[2] = _pd_alpha_blend(p[2], color.r, color.a);
                                p += 3;
                        }
                }
        }
        return 0;
}

/* Area coverage of a rounded-rect corner. The pixel is sampled on a 4x4 grid:
 * a linear distance ramp (1 - d) leaves visible facets on small circles, while
 * averaging sub-samples reproduces the true covered fraction. */
static double rounded_coverage(double px, double py, double w, double h,
                               const unsigned int radii[4])
{
        double cx, cy, r, dx, dy;
        int i, j, hits = 0;

        if (px < radii[0] && py < radii[0]) {
                cx = cy = r = radii[0];
        } else if (px > w - radii[1] && py < radii[1]) {
                cx = w - radii[1];
                cy = r = radii[1];
        } else if (px > w - radii[2] && py > h - radii[2]) {
                cx = w - radii[2];
                cy = h - radii[2];
                r = radii[2];
        } else if (px < radii[3] && py > h - radii[3]) {
                cx = radii[3];
                cy = h - radii[3];
                r = radii[3];
        } else {
                return 1.0;
        }
        if (r <= 0.0) {
                return 1.0;
        }
        px -= 0.5;
        py -= 0.5;
        for (j = 0; j < 4; ++j) {
                for (i = 0; i < 4; ++i) {
                        dx = px + (i + 0.5) / 4.0 - cx;
                        dy = py + (j + 0.5) / 4.0 - cy;
                        if (dx * dx + dy * dy <= r * r) {
                                ++hits;
                        }
                }
        }
        return hits / 16.0;
}

/* Blend one source pixel over one destination pixel with an extra coverage
 * factor, matching the semantics of pd_canvas_mix(). */
static void pd_canvas_mix_pixel(pd_canvas_t *dst, const pd_canvas_t *src,
                                int dx, int dy, int sx, int sy, double cov,
                                bool with_alpha)
{
        pd_color_t *d;
        const pd_color_t *s;
        pd_canvas_t *dst_root;
        const pd_canvas_t *src_root;
        pd_rect_t quote;
        int ox = 0, oy = 0;
        uint8_t a;

        if (cov <= 0.0) {
                return;
        }
        /* Source and destination may be quotes: their `bytes` is NULL and
         * pixel_at() only understands real canvases. Resolve the quote chain
         * and translate the local coordinates into the root canvas. */
        src_root = src;
        while (src_root->quote.is_valid && src_root->quote.source) {
                pd_canvas_get_quote_rect(src_root, &quote);
                ox += quote.x;
                oy += quote.y;
                src_root = src_root->quote.source;
        }
        sx += ox;
        sy += oy;
        if (sx < 0 || sy < 0 || sx >= (int)src_root->width ||
            sy >= (int)src_root->height) {
                return;
        }
        dst_root = dst;
        while (dst_root->quote.is_valid && dst_root->quote.source) {
                pd_canvas_get_quote_rect(dst_root, &quote);
                dx += quote.x;
                dy += quote.y;
                dst_root = dst_root->quote.source;
        }
        if (dx < 0 || dy < 0 || dx >= (int)dst_root->width ||
            dy >= (int)dst_root->height) {
                return;
        }
        d = pd_canvas_pixel_at(dst_root, dx, dy);
        s = pd_canvas_pixel_at(src_root, sx, sy);
        if (src->color_type == PD_COLOR_TYPE_RGB888) {
                if (cov < 1.0) {
                        return;
                }
                memcpy(d, s, 3);
                return;
        }
        a = (uint8_t)(s->a * (src->opacity < 1.0 ? src->opacity : 1.0) * cov);
        if (a == 0) {
                return;
        }
        if (dst->color_type == PD_COLOR_TYPE_ARGB8888) {
                pd_color_t px = *s;

                px.a = a;
                if (with_alpha) {
                        pd_over_pixel(d, &px, 1.0);
                } else {
                        pd_blend_pixel(d, &px, a);
                }
        } else {
                unsigned char *p = (unsigned char *)d;

                p[0] = _pd_alpha_blend(p[0], s->b, a);
                p[1] = _pd_alpha_blend(p[1], s->g, a);
                p[2] = _pd_alpha_blend(p[2], s->r, a);
        }
}

int pd_canvas_mix_rounded(pd_canvas_t *dst, const pd_canvas_t *src, int left,
                          int top, bool with_alpha, const pd_rect_t *clip,
                          const unsigned int radii[4])
{
        int y, i, lw, rw, limit;
        unsigned int r[4] = { radii[0], radii[1], radii[2], radii[3] };
        pd_canvas_t sub;
        pd_rect_t src_rect;

        if (!pd_canvas_is_valid(dst) || !pd_canvas_is_valid(src) ||
            clip->width < 1 || clip->height < 1) {
                return -1;
        }
        limit = (clip->width < clip->height ? clip->width : clip->height) / 2;
        for (i = 0; i < 4; ++i) {
                if (r[i] > (unsigned int)limit) {
                        r[i] = (unsigned int)limit;
                }
        }
        for (y = 0; y < clip->height; ++y) {
                double py = y + 0.5;

                lw = py < r[0] ? (int)r[0]
                               : (py > clip->height - r[3] ? (int)r[3] : 0);
                rw = py < r[1] ? (int)r[1]
                               : (py > clip->height - r[2] ? (int)r[2] : 0);
                /* Intersect the row span with the background image instead of
                 * quoting a negative source rect and drawing the clipped
                 * result at the clip edge. The latter loses the image's
                 * horizontal offset and left-aligns centered backgrounds. */
                {
                        int span_left = clip->x + lw;
                        int span_right = clip->x + (int)clip->width - rw;
                        int img_left = left;
                        int img_right = left + (int)src->width;
                        int x0 = span_left > img_left ? span_left : img_left;
                        int x1 =
                            span_right < img_right ? span_right : img_right;
                        int y0 = clip->y + y;
                        int sy = y0 - top;

                        if (x1 > x0 && sy >= 0 && sy < (int)src->height) {
                                src_rect.x = x0 - left;
                                src_rect.y = sy;
                                src_rect.width = x1 - x0;
                                src_rect.height = 1;
                                pd_canvas_quote(&sub, (pd_canvas_t *)src,
                                                &src_rect);
                                pd_canvas_mix(dst, &sub, x0, y0, with_alpha);
                        }
                }
                for (i = 0; i < lw; ++i) {
                        double cov = rounded_coverage(i + 0.5, py, clip->width,
                                                      clip->height, r);

                        pd_canvas_mix_pixel(dst, src, clip->x + i, clip->y + y,
                                            clip->x + i - left,
                                            clip->y + y - top, cov, with_alpha);
                }
                for (i = clip->width - rw; i < clip->width; ++i) {
                        double cov = rounded_coverage(i + 0.5, py, clip->width,
                                                      clip->height, r);

                        pd_canvas_mix_pixel(dst, src, clip->x + i, clip->y + y,
                                            clip->x + i - left,
                                            clip->y + y - top, cov, with_alpha);
                }
        }
        return 0;
}

int pd_canvas_fill_rounded(pd_canvas_t *canvas, pd_color_t color,
                           const pd_rect_t *rect, const unsigned int radii[4])
{
        int y, i, lw, rw, limit;
        unsigned int r[4] = { radii[0], radii[1], radii[2], radii[3] };
        pd_rect_t span;

        if (!pd_canvas_is_valid(canvas) || rect->width < 1 ||
            rect->height < 1) {
                return -1;
        }
        limit = (rect->width < rect->height ? rect->width : rect->height) / 2;
        for (i = 0; i < 4; ++i) {
                if (r[i] > (unsigned int)limit) {
                        r[i] = (unsigned int)limit;
                }
        }
        for (y = 0; y < rect->height; ++y) {
                double py = y + 0.5;

                lw = py < r[0] ? (int)r[0]
                               : (py > rect->height - r[3] ? (int)r[3] : 0);
                rw = py < r[1] ? (int)r[1]
                               : (py > rect->height - r[2] ? (int)r[2] : 0);
                if (rect->width - rw > lw) {
                        span.x = rect->x + lw;
                        span.y = rect->y + y;
                        span.width = rect->width - rw - lw;
                        span.height = 1;
                        pd_canvas_fill_rect(canvas, color, span);
                }
                for (i = 0; i < lw; ++i) {
                        double cov = rounded_coverage(i + 0.5, py, rect->width,
                                                      rect->height, r);
                        pd_color_t c = color;

                        if (cov <= 0.0) {
                                continue;
                        }
                        c.a = (uint8_t)(c.a * cov);
                        span.x = rect->x + i;
                        span.y = rect->y + y;
                        span.width = 1;
                        span.height = 1;
                        pd_canvas_fill_rect(canvas, c, span);
                }
                for (i = rect->width - rw; i < rect->width; ++i) {
                        double cov = rounded_coverage(i + 0.5, py, rect->width,
                                                      rect->height, r);
                        pd_color_t c = color;

                        if (cov <= 0.0) {
                                continue;
                        }
                        c.a = (uint8_t)(c.a * cov);
                        span.x = rect->x + i;
                        span.y = rect->y + y;
                        span.width = 1;
                        span.height = 1;
                        pd_canvas_fill_rect(canvas, c, span);
                }
        }
        return 0;
}

int pd_canvas_clear_rect(pd_canvas_t *canvas, pd_color_t color, pd_rect_t rect)
{
        int x, y;
        unsigned char *p;

        if (pd_canvas_begin_writing(&canvas, &rect) != 0) {
                return -1;
        }
        for (y = 0; y < rect.height; ++y) {
                p = pd_canvas_pixel_at(canvas, rect.x, rect.y + y);
                if (canvas->color_type == PD_COLOR_TYPE_ARGB8888) {
                        for (x = 0; x < rect.width; ++x, p += 4) {
                                *(pd_color_t *)p = color;
                        }
                } else {
                        for (x = 0; x < rect.width; ++x) {
                                *p++ = color.b;
                                *p++ = color.g;
                                *p++ = color.r;
                        }
                }
        }
        return 0;
}
