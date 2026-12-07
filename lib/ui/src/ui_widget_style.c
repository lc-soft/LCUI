/*
 * lib/ui/src/ui_widget_style.c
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
#include <string.h>
#include <css.h>
#include <ui/base.h>
#include <ui/metrics.h>
#include <ui/style.h>
#include <ui/image.h>
#include "ui_widget.h"
#include "ui_widget_image.h"
#include "ui_widget_style.h"

css_selector_node_t *ui_widget_create_selector_node(ui_widget_t *w)
{
        int i;
        css_selector_node_t *sn;

        sn = malloc(sizeof(css_selector_node_t));
        memset(sn, 0, sizeof(css_selector_node_t));
        if (w->id) {
                sn->id = y_strdup(w->id);
        }
        if (w->type) {
                sn->type = y_strdup(w->type);
        }
        for (i = 0; w->classes && w->classes[i]; ++i) {
                strlist_sorted_add(&sn->classes, w->classes[i]);
        }
        for (i = 0; w->status && w->status[i]; ++i) {
                strlist_sorted_add(&sn->status, w->status[i]);
        }
        css_selector_node_update(sn);
        return sn;
}

css_selector_t *ui_widget_create_selector(ui_widget_t *w)
{
        int i = 0;
        list_t list;
        css_selector_t *s;
        ui_widget_t *parent;
        list_node_t *node;

        s = css_selector_create(NULL);
        list_create(&list);
        for (parent = w; parent; parent = parent->parent) {
                if (parent->id || parent->type || parent->classes ||
                    parent->status) {
                        list_append(&list, parent);
                }
        }
        if (list.length >= CSS_SELECTOR_MAX_DEPTH) {
                list_destroy(&list, NULL);
                css_selector_destroy(s);
                return NULL;
        }
        for (list_each_reverse(node, &list)) {
                parent = node->data;
                s->nodes[i] = ui_widget_create_selector_node(parent);
                s->rank += s->nodes[i]->rank;
                i += 1;
        }
        list_destroy(&list, NULL);
        s->nodes[i] = NULL;
        s->length = i;
        css_selector_update(s);
        return s;
}

static int ui_widget_compare_selector_names(const void *a, const void *b)
{
        const char *name_a = *(const char *const *)a;
        const char *name_b = *(const char *const *)b;

        return strcmp(name_a, name_b);
}

static bool ui_widget_fullname_append(char *buf, size_t size, size_t *len,
                                      const char *prefix, const char *name)
{
        int count;

        if (*len >= size) {
                return false;
        }
        count = snprintf(buf + *len, size - *len, "%s%s", prefix, name);
        if (count < 0 || (size_t)count >= size - *len) {
                return false;
        }
        *len += (size_t)count;
        return true;
}

static size_t ui_widget_selector_fullname_from_node(ui_widget_t *w, char *buf,
                                                    size_t size)
{
        css_selector_node_t *node = ui_widget_create_selector_node(w);

        if (node->fullname) {
                snprintf(buf, size, "%s", node->fullname);
        } else {
                snprintf(buf, size, "*");
        }
        css_selector_node_destroy(node);
        return strlen(buf);
}

size_t ui_widget_selector_fullname(ui_widget_t *w, char *buf, size_t size)
{
        const char *classes[CSS_SELECTOR_MAX_DEPTH];
        const char *statuses[CSS_SELECTOR_MAX_DEPTH];
        size_t class_count = 0, status_count = 0, len = 0;
        bool ok = true;
        int i;

        if (!w || !buf || size == 0) {
                return 0;
        }
        buf[0] = 0;
        for (i = 0; w->classes && w->classes[i]; ++i) {
                if (class_count >= CSS_SELECTOR_MAX_DEPTH) {
                        return ui_widget_selector_fullname_from_node(w, buf,
                                                                     size);
                }
                classes[class_count++] = w->classes[i];
        }
        for (i = 0; w->status && w->status[i]; ++i) {
                if (status_count >= CSS_SELECTOR_MAX_DEPTH) {
                        return ui_widget_selector_fullname_from_node(w, buf,
                                                                     size);
                }
                statuses[status_count++] = w->status[i];
        }
        if (class_count > 1) {
                qsort((void *)classes, class_count, sizeof(classes[0]),
                      ui_widget_compare_selector_names);
        }
        if (status_count > 1) {
                qsort((void *)statuses, status_count, sizeof(statuses[0]),
                      ui_widget_compare_selector_names);
        }
        if (w->type) {
                ok = ui_widget_fullname_append(buf, size, &len, "", w->type);
        }
        if (ok && w->id) {
                ok = ui_widget_fullname_append(buf, size, &len, "#", w->id);
        }
        for (i = 0; ok && i < (int)class_count; ++i) {
                ok =
                    ui_widget_fullname_append(buf, size, &len, ".", classes[i]);
        }
        for (i = 0; ok && i < (int)status_count; ++i) {
                ok = ui_widget_fullname_append(buf, size, &len, ":",
                                               statuses[i]);
        }
        if (!ok) {
                return ui_widget_selector_fullname_from_node(w, buf, size);
        }
        if (len == 0) {
                snprintf(buf, size, "*");
                return 1;
        }
        return len;
}

static bool ui_style_value_is_inherit(const css_style_value_t *value)
{
        return value && value->type == CSS_ARRAY_VALUE &&
               css_style_value_get_array_length(value) == 1 &&
               value->array_value[0].type == CSS_KEYWORD_VALUE &&
               value->array_value[0].keyword_value == CSS_KEYWORD_INHERIT;
}

static bool ui_style_value_is_percentage(const css_style_value_t *value)
{
        return value && value->type == CSS_ARRAY_VALUE &&
               css_style_value_get_array_length(value) == 1 &&
               value->array_value[0].type == CSS_UNIT_VALUE &&
               value->array_value[0].unit_value.unit == CSS_UNIT_PERCENT;
}

static void ui_widget_update_style_dependencies(ui_widget_t *w,
                                                css_style_decl_t *style)
{
        unsigned i;
        css_prop_t *prop;
        css_propdef_t *propdef;

        memset(w->style_dependencies, 0, sizeof(w->style_dependencies));
        for (i = 0; i < STYLE_KEY_TOTAL; ++i) {
                propdef = css_get_propdef((int)i);
                prop = css_style_decl_find(style, (int)i);
                if (ui_style_value_is_inherit(prop ? &prop->value : NULL) ||
                    (!prop && propdef->inherited) ||
                    (i == css_prop_font_size && prop &&
                     ui_style_value_is_percentage(&prop->value))) {
                        w->style_dependencies[i / 32] |= 1U << (i % 32);
                }
        }
}

static size_t ui_widget_get_style_changes(ui_widget_t *w, int type,
                                          const char *name, size_t first_group,
                                          size_t last_group)
{
        css_selector_t *s;
        list_t selector_names;
        list_node_t *node;

        size_t i, n, len;
        size_t count = 0;
        bool used = false;
        unsigned required_scope = 0;
        css_name_type_t name_type;
        char ch, *str, **names = NULL;

        switch (type) {
        case 0:
                ch = '.';
                name_type = CSS_NAME_CLASS;
                break;
        case 1:
                ch = ':';
                name_type = CSS_NAME_STATUS;
                break;
        default:
                return 0;
        }
        n = y_strsplit(name, " ", &names);
        /* 为分割出来的字符串加上前缀 */
        for (i = 0; i < n; ++i) {
                len = strlen(names[i]) + 2;
                str = malloc(len * sizeof(char));
                strcpy(str + 1, names[i]);
                str[0] = ch;
                free(names[i]);
                names[i] = str;
        }
        if (first_group == 0) {
                required_scope |= CSS_SELECTOR_NAME_SELF;
        }
        if (last_group > 1) {
                required_scope |= CSS_SELECTOR_NAME_ANCESTOR;
        }
        for (i = 0; i < n && required_scope; ++i) {
                if (css_selector_name_scope(name_type, names[i] + 1) &
                    required_scope) {
                        used = true;
                        break;
                }
        }
        if (!used) {
                for (i = 0; i < n; ++i) {
                        free(names[i]);
                }
                free(names);
                return 0;
        }
        list_create(&selector_names);
        s = ui_widget_create_selector(w);
        css_selector_node_get_name_list(s->nodes[s->length - 1],
                                        &selector_names);
        for (list_each(node, &selector_names)) {
                char *selector_name = node->data;
                /* 过滤掉不包含 name 中存在的名称 */
                for (i = 0; i < n; ++i) {
                        char *p = strstr(selector_name, names[i]);
                        if (p) {
                                p += strlen(names[i]);
                                switch (*p) {
                                case 0:
                                case ':':
                                case '.':
                                        break;
                                default:
                                        continue;
                                }
                                break;
                        }
                }
                if (i == n) {
                        continue;
                }
                for (i = first_group; i < last_group; ++i) {
                        count += css_query_selector_from_group(
                            (int)i, selector_name, s, NULL);
                }
        }
        css_selector_destroy(s);
        list_destroy(&selector_names, free);
        for (i = 0; names[i]; ++i) {
                free(names[i]);
        }
        free(names);
        return count;
}

size_t ui_widget_get_children_style_changes(ui_widget_t *w, int type,
                                            const char *name)
{
        return ui_widget_get_style_changes(w, type, name, 1,
                                           css_get_groups_length());
}

size_t ui_widget_get_self_style_changes(ui_widget_t *w, int type,
                                        const char *name)
{
        return ui_widget_get_style_changes(w, type, name, 0, 1);
}

void ui_widget_update_children_style(ui_widget_t *w)
{
        list_node_t *node;
        w->update.should_update_children = true;
        for (list_each(node, &w->children)) {
                ui_widget_request_update_style(node->data);
                ui_widget_update_children_style(node->data);
        }
}

void ui_widget_refresh_children_style(ui_widget_t *w)
{
        list_node_t *node;
        w->update.should_update_children = true;
        for (list_each(node, &w->children)) {
                ui_widget_request_refresh_style(node->data);
                ui_widget_refresh_children_style(node->data);
        }
}

void ui_widget_get_style(ui_widget_t *w, int key, css_style_value_t *value)
{
        const css_prop_t *prop;

        if (w->custom_style) {
                prop = css_style_decl_find(w->custom_style, key);
                if (prop) {
                        *value = prop->value;
                        return;
                }
        }
        value->type = CSS_NO_VALUE;
}

void ui_widget_set_style(ui_widget_t *w, int key,
                         const css_style_value_t *value)
{
        if (w->custom_style) {
                css_style_decl_set(w->custom_style, key, value);
        } else {
                w->custom_style = css_style_decl_create();
                css_style_decl_add(w->custom_style, key, value);
        }
        ui_widget_request_update_style(w);
}

int ui_widget_unset_style(ui_widget_t *w, int key)
{
        if (!w->custom_style) {
                return -1;
        }
        ui_widget_request_update_style(w);
        return css_style_decl_remove(w->custom_style, key);
}

int ui_widget_set_style_string(ui_widget_t *w, const char *property,
                               const char *css_text)
{
        const css_propdef_t *propdef;
        css_prop_t *prop;
        list_node_t *node;
        css_style_decl_t *style;
        css_style_value_t value;
        int result;

        propdef = css_get_propdef_by_name(property);
        if (!propdef) {
                return -1;
        }
        if (propdef->key >= 0) {
                if (css_parse_property_value(propdef, css_text, &value) <= 0) {
                        return -2;
                }
                ui_widget_set_style(w, propdef->key, &value);
                css_style_value_destroy(&value);
                return 0;
        }
        style = css_style_decl_create();
        result = css_style_decl_add_property(style, propdef, css_text);
        if (result > 0) {
                if (!w->custom_style) {
                        w->custom_style = css_style_decl_create();
                }
                for (list_each(node, style)) {
                        prop = node->data;
                        css_style_decl_set(w->custom_style, prop->key,
                                           &prop->value);
                }
                ui_widget_request_update_style(w);
        }
        css_style_decl_destroy(style);
        if (propdef->parse(propdef, css_text, w->custom_style) <= 0) {
                return -2;
        }
        /* 与长写分支保持一致：写入自定义样式后必须请求刷新计算样式 */
        ui_widget_request_update_style(w);
        return 0;
}

void ui_widget_set_style_unit_value(ui_widget_t *w, int key,
                                    css_numeric_value_t value, css_unit_t unit)
{
        css_style_value_t v;

        v.unit_value.value = value;
        v.unit_value.unit = unit;
        v.type = CSS_UNIT_VALUE;
        ui_widget_set_style(w, key, &v);
}

void ui_widget_set_style_color_value(ui_widget_t *w, int key,
                                     css_color_value_t value)
{
        css_style_value_t v;

        v.type = CSS_COLOR_VALUE;
        v.color_value = value;
        ui_widget_set_style(w, key, &v);
}

void ui_widget_set_style_numeric_value(ui_widget_t *w, int key,
                                       css_numeric_value_t value)
{
        css_style_value_t v;

        v.type = CSS_NUMERIC_VALUE;
        v.numeric_value = value;
        ui_widget_set_style(w, key, &v);
}

void ui_widget_set_style_keyword_value(ui_widget_t *w, int key,
                                       css_keyword_value_t value)
{
        css_style_value_t v;

        v.keyword_value = value;
        v.type = CSS_KEYWORD_VALUE;
        ui_widget_set_style(w, key, &v);
}

void ui_widget_resolve_background(ui_widget_t *w)
{
        float scale;
        float old_width;
        float old_height;
        float old_x;
        float old_y;
        ui_image_t *image;
        pd_canvas_t *img;
        css_computed_style_t *s = &w->computed_style;
        ui_rect_t *box;

        if (!s->background_image) {
                return;
        }
        image = ui_widget_get_background_image(w);
        if (!image) {
                return;
        }
        img = &image->data;
        old_width = s->background_width;
        old_height = s->background_height;
        old_x = s->background_position_x;
        old_y = s->background_position_y;

        switch (s->type_bits.background_clip) {
        case CSS_BACKGROUND_CLIP_PADDING_BOX:
                box = &w->padding_box;
                break;
        case CSS_BACKGROUND_CLIP_CONTENT_BOX:
                box = &w->content_box;
                break;
        default:
                box = &w->border_box;
                break;
        }
        CSS_COPY_LENGTH(s, &w->specified_style, background_width);
        CSS_COPY_LENGTH(s, &w->specified_style, background_height);
        CSS_COPY_LENGTH(s, &w->specified_style, background_position_x);
        CSS_COPY_LENGTH(s, &w->specified_style, background_position_y);
        switch (s->type_bits.background_width) {
        case CSS_BACKGROUND_SIZE_COVER:
                scale = 1.f * box->width / img->width;
                scale = y_max(scale, 1.f * box->height / img->height);
                CSS_SET_FIXED_LENGTH(s, background_width, scale * img->width);
                CSS_SET_FIXED_LENGTH(s, background_height, scale * img->height);
                break;
        case CSS_BACKGROUND_SIZE_CONTAIN:
                scale = 1.f * box->width / img->width;
                scale = y_min(scale, 1.f * box->height / img->height);
                CSS_SET_FIXED_LENGTH(s, background_width, scale * img->width);
                CSS_SET_FIXED_LENGTH(s, background_height, scale * img->height);
                break;
        case CSS_BACKGROUND_SIZE_SET:
                if (IS_CSS_PERCENTAGE(s, background_width)) {
                        CSS_SET_FIXED_LENGTH(
                            s, background_width,
                            s->background_width * box->width / 100.f);
                }
                break;
        default:
                break;
        }
        switch (s->type_bits.background_height) {
        case CSS_BACKGROUND_SIZE_SET:
                if (IS_CSS_PERCENTAGE(s, background_height)) {
                        CSS_SET_FIXED_LENGTH(
                            s, background_height,
                            s->background_height * box->height / 100.f);
                }
                break;
        default:
                break;
        }
        if (s->type_bits.background_width == CSS_BACKGROUND_SIZE_AUTO) {
                if (s->type_bits.background_height ==
                    CSS_BACKGROUND_SIZE_AUTO) {
                        CSS_SET_FIXED_LENGTH(s, background_height,
                                             1.f * img->height);
                }
                CSS_SET_FIXED_LENGTH(
                    s, background_width,
                    s->background_height * img->width / img->height);
        } else if (s->type_bits.background_height == CSS_BACKGROUND_SIZE_AUTO) {
                CSS_SET_FIXED_LENGTH(
                    s, background_height,
                    s->background_width * img->height / img->width);
        }
        // See more:
        // https://developer.mozilla.org/en-US/docs/Web/CSS/background-position#regarding-percentages
        if (IS_CSS_PERCENTAGE(s, background_position_x)) {
                CSS_SET_FIXED_LENGTH(s, background_position_x,
                                     (box->width - s->background_width) *
                                         s->background_position_x / 100.f);
        }
        if (IS_CSS_PERCENTAGE(s, background_position_y)) {
                CSS_SET_FIXED_LENGTH(s, background_position_y,
                                     (box->height - s->background_height) *
                                         s->background_position_y / 100.f);
        }
        if (s->background_width != old_width ||
            s->background_height != old_height ||
            s->background_position_x != old_x ||
            s->background_position_y != old_y) {
                ui_widget_mark_dirty_rect(w, NULL, UI_BOX_TYPE_BORDER_BOX);
        }
}

static void ui_widget_destroy_background_style(ui_widget_t *w)
{
        ui_widget_image_release(w);
}

void ui_widget_compute_style(ui_widget_t *w)
{
        if (w->parent) {
                css_compute_absolute_values(&w->parent->computed_style,
                                            &w->computed_style, &ui_metrics);
        }
}

void ui_widget_update_style(ui_widget_t *w)
{
        css_computed_style_t new_style;
        css_style_decl_t *style;
        char *old_background = NULL;
        bool reuse_background;

        memset(&new_style, 0, sizeof(new_style));

        if (w->computed_style.background_image) {
                old_background = y_strdup(w->computed_style.background_image);
        }
        style = css_style_decl_create();
        if (w->custom_style) {
                css_style_decl_merge(style, w->custom_style);
        }
        css_style_decl_merge(style, w->matched_style);
        ui_widget_update_style_dependencies(w, style);
        css_cascade_style_with_parent(
            style, w->parent ? &w->parent->specified_style : NULL, &new_style);
        css_style_decl_destroy(style);

        /* Rebuild the background image only when the URL changed. Recreating
         * it would fire the load handler, which resolves cover geometry from
         * the box current at that moment; a style refresh is not a reason to
         * throw the crop away. */
        reuse_background =
            old_background && new_style.background_image &&
            strcmp(old_background, new_style.background_image) == 0;
        css_computed_style_destroy(&w->specified_style);
        w->specified_style = new_style;
        w->computed_style = new_style;
        /* Rebuild the request only when the URL changed. A style refresh keeps
         * the existing variant (and any resolved cover crop). */
        if (!reuse_background) {
                ui_widget_image_set_url(w, new_style.background_image);
        }
        if (w->image && w->image->path) {
                ui_widget_resolve_background(w);
        }
        free(old_background);
        ui_widget_compute_style(w);
}

void ui_widget_destroy_style(ui_widget_t *w)
{
        w->matched_style = NULL;
        ui_widget_destroy_background_style(w);
        if (w->custom_style) {
                css_style_decl_destroy(w->custom_style);
        }
        css_computed_style_destroy(&w->specified_style);
}
