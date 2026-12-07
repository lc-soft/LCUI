/*
 * lib/ui/src/ui_updater.c
 *
 * Copyright (c) 2023-2026, Liu Chao <hello@lcui.dev> All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * This file is part of LCUI, distributed under the MIT License found
 * in the LICENSE.TXT file in the root directory of this source tree.
 */

// #define UI_DEBUG_ENABLED
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <yutil.h>
#include <css.h>
#include <ui/base.h>
#include <ui/style.h>
#include <ui/rect.h>
#include <ui/metrics.h>
#include <ui/mutation_observer.h>
#include <ui/hash.h>
#include <ui/image.h>
#include <ui/updater.h>
#include "ui_debug.h"
#include "ui_diff.h"
#include "ui_updater.h"
#include "ui_mutation_observer.h"
#include "ui_widget_style.h"
#include "ui_widget_image.h"
#include "ui_widget_observer.h"
#include "ui_resizer.h"
#include "ui_widget_layout.h"
#include "ui_widget.h"

/** dict_t<hash, css_style_decl_t*> */
static dict_t *ui_style_cache = NULL;

/**
 * dict_t<self selector fullname, dict_t<ancestor fullname, char*>>
 *
 * Caches which ancestor compound selectors may affect a widget style. The
 * ancestor names come from the CSS rule index, so no rule needs to be
 * matched just to build a cache key.
 */
static dict_t *ui_ancestor_cache = NULL;
static dict_type_t ui_ancestor_cache_type;
static dict_type_t ui_ancestor_set_type;

/**
 * dict_t<compound fullname, dict_t<subset name, char*>>
 *
 * A rule ancestor selector such as `.foo` matches a widget ancestor whose
 * compound selector is `.foo:first-child`. Name subsets are cached so hash
 * generation does not rebuild them for every ancestor of every widget.
 */
static dict_t *ui_selector_names_cache = NULL;
static dict_type_t ui_selector_names_cache_type;
static dict_type_t ui_selector_name_set_type;

/** list_t<ui_updater_t*> */
static list_t ui_updaters;

static ui_updater_t *ui_default_updater = NULL;

static bool ui_profile_enabled(void)
{
        static int enabled = -1;

        if (enabled < 0) {
                enabled = getenv("LCUI_PROFILE") ? 1 : 0;
        }
        return enabled > 0;
}

typedef struct {
        int64_t match_style;
        int64_t update_style;
        int64_t reflow;
        int64_t select_style;
        int64_t hash;
        size_t match_count;
        size_t style_count;
        size_t reflow_count;
        size_t cache_hit;
        size_t cache_miss;
        size_t no_hash;
} ui_profile_stats_t;

static ui_profile_stats_t ui_profile;

typedef struct ui_style_deps {
        dict_t *names;
        dict_t *matches;
} ui_style_deps_t;

static void ui_style_deps_destroy(void *privdata, void *val)
{
        ui_style_deps_t *deps = val;

        dict_destroy(deps->names);
        dict_destroy(deps->matches);
        free(deps);
}

static void ui_name_set_destroy(void *privdata, void *val)
{
        dict_destroy(val);
}

static void ui_style_cache_reset(void)
{
        if (ui_style_cache) {
                /* Values are owned by the CSS selector cache. */
                dict_empty(ui_style_cache, NULL);
        }
        if (ui_ancestor_cache) {
                dict_empty(ui_ancestor_cache, NULL);
        }
        if (ui_selector_names_cache) {
                dict_empty(ui_selector_names_cache, NULL);
        }
}

static dict_t *ui_style_get_selector_names(ui_widget_t *widget)
{
        char fullname[CSS_SELECTOR_MAX_LEN];
        list_t names;
        list_node_t *node;
        dict_t *set;
        css_selector_node_t *selector_node;

        if (!ui_selector_names_cache) {
                return NULL;
        }
        ui_widget_selector_fullname(widget, fullname, sizeof(fullname));
        set = dict_fetch_value(ui_selector_names_cache, fullname);
        if (set) {
                return set;
        }
        set = dict_create(&ui_selector_name_set_type, NULL);
        selector_node = ui_widget_create_selector_node(widget);
        list_create(&names);
        css_selector_node_get_name_list(selector_node, &names);
        for (list_each(node, &names)) {
                dict_add(set, node->data, (void *)1);
        }
        list_destroy(&names, free);
        css_selector_node_destroy(selector_node);
        dict_add(ui_selector_names_cache, fullname, set);
        return set;
}

bool ui_style_requires_ancestor(ui_widget_t *ancestor, ui_style_deps_t *deps)
{
        char fullname[CSS_SELECTOR_MAX_LEN];
        dict_iterator_t *iter;
        dict_entry_t *entry;
        dict_t *names;
        void *cached;
        bool required = false;

        if (!deps) {
                return false;
        }
        ui_widget_selector_fullname(ancestor, fullname, sizeof(fullname));
        cached = dict_fetch_value(deps->matches, fullname);
        if (cached) {
                return cached == (void *)1;
        }
        names = ui_style_get_selector_names(ancestor);
        if (names) {
                iter = dict_get_iterator(names);
                while ((entry = dict_next(iter))) {
                        if (dict_fetch_value(deps->names,
                                             dict_get_key(entry))) {
                                required = true;
                                break;
                        }
                }
                dict_destroy_iterator(iter);
        }
        dict_add(deps->matches, fullname,
                 (void *)(required ? (size_t)1 : (size_t)2));
        return required;
}

ui_style_deps_t *ui_style_get_ancestor_dependencies(ui_widget_t *widget)
{
        const char *key;
        list_t names;
        list_node_t *node;
        ui_style_deps_t *deps;
        css_selector_node_t *selector_node;

        if (!ui_ancestor_cache) {
                return NULL;
        }
        selector_node = ui_widget_create_selector_node(widget);
        key = selector_node->fullname ? selector_node->fullname : "*";
        deps = dict_fetch_value(ui_ancestor_cache, key);
        if (!deps) {
                deps = malloc(sizeof(ui_style_deps_t));
                deps->names = dict_create(&ui_ancestor_set_type, NULL);
                deps->matches = dict_create(&ui_ancestor_set_type, NULL);
                list_create(&names);
                css_selector_collect_ancestors(selector_node, &names);
                for (list_each(node, &names)) {
                        dict_add(deps->names, node->data, (void *)1);
                }
                list_destroy(&names, free);
                dict_add(ui_ancestor_cache, (void *)key, deps);
        }
        css_selector_node_destroy(selector_node);
        return deps;
}

static uint64_t ui_style_dict_hash(const void *key)
{
        return (*(unsigned int *)key);
}

static int ui_style_dict_string_key_compare(void *privdata, const void *key1,
                                            const void *key2)
{
        return *(unsigned int *)key1 == *(unsigned int *)key2;
}

static void ui_style_dict_string_key_free(void *privdata, void *key)
{
        free(key);
}

static void *ui_style_dict_string_key_dup(void *privdata, const void *key)
{
        unsigned int *newkey = malloc(sizeof(unsigned int));
        *newkey = *(unsigned int *)key;
        return newkey;
}

void ui_widget_request_refresh_children(ui_widget_t *widget)
{
        ui_widget_t *child;
        list_node_t *node;

        widget->update.should_update_children = true;
        for (list_each(node, &widget->children)) {
                child = node->data;
                child->update.should_refresh_style = true;
                ui_widget_request_refresh_children(child);
        }
}

void ui_widget_request_update(ui_widget_t *w)
{
        w->update.should_update_self = true;
        for (w = w->parent; w; w = w->parent) {
                w->update.should_update_children = true;
        }
}

void ui_widget_request_reflow(ui_widget_t *w)
{
        ui_widget_t *ancestor;

        w->update.should_reflow = true;
        ui_widget_request_update(w);
        /* A reflow request can change the intrinsic height cached on the
         * widget itself or on any ancestor that contains it. Invalidate by
         * dependency rather than by the transient should_reflow flag: the
         * flag remains set while the parent performs its nested measurement,
         * but a fresh same-width result must still be reusable in later flex
         * basis passes. */
        for (ancestor = w; ancestor; ancestor = ancestor->parent) {
                ancestor->has_measured = false;
        }
}

void ui_widget_set_rules(ui_widget_t *w, const ui_widget_rules_t *rules)
{
        ui_widget_use_extra_data(w);
        if (rules) {
                w->extra->rules = *rules;
        } else {
                memset(&w->extra->rules, 0, sizeof(ui_widget_rules_t));
        }
        w->extra->update_progress = 0;
        w->extra->default_max_update_count = 2048;
}

static void ui_widget_update_stacking_context(ui_widget_t *w)
{
        ui_widget_t *child, *target;
        css_computed_style_t *s, *ts;
        list_node_t *node, *target_node;
        list_t *list;

        list = &w->stacking_context;
        list_destroy_without_node(list, NULL);
        for (list_each(node, &w->children)) {
                child = node->data;
                s = &child->computed_style;
                if (child->state < UI_WIDGET_STATE_READY) {
                        continue;
                }
                for (list_each(target_node, list)) {
                        target = target_node->data;
                        ts = &target->computed_style;
                        if (s->z_index == ts->z_index) {
                                if (s->type_bits.position ==
                                    ts->type_bits.position) {
                                        if (child->index < target->index) {
                                                continue;
                                        }
                                } else if (s->type_bits.position <
                                           ts->type_bits.position) {
                                        continue;
                                }
                        } else if (s->z_index < ts->z_index) {
                                continue;
                        }
                        list_link(list, target_node->prev, &child->node_show);
                        break;
                }
                if (!target_node) {
                        list_append_node(list, &child->node_show);
                }
        }
}

static void ui_widget_match_style(ui_widget_t *w)
{
        int64_t t = 0;
        bool profile = ui_profile_enabled();
        css_selector_t *selector;
        css_style_decl_t *style;

        if (w->update.should_refresh_style) {
                if (profile) {
                        t = y_gettime();
                }
                ui_widget_generate_self_hash(w);
                if (profile) {
                        ui_profile.hash += y_gettime() - t;
                }
        }
        if (w->hash) {
                style = dict_fetch_value(ui_style_cache, &w->hash);
                if (!style) {
                        if (profile) {
                                ui_profile.cache_miss++;
                                t = y_gettime();
                        }
                        selector = ui_widget_create_selector(w);
                        style = css_select_style_with_cache(selector);
                        dict_add(ui_style_cache, &w->hash, style);
                        css_selector_destroy(selector);
                        if (profile) {
                                ui_profile.select_style += y_gettime() - t;
                        }
                } else if (profile) {
                        ui_profile.cache_hit++;
                }
                w->matched_style = style;
        } else {
                if (profile) {
                        ui_profile.no_hash++;
                        t = y_gettime();
                }
                selector = ui_widget_create_selector(w);
                w->matched_style = css_select_style_with_cache(selector);
                css_selector_destroy(selector);
                if (profile) {
                        ui_profile.select_style += y_gettime() - t;
                }
        }
}

static size_t ui_widget_update_visible_children(ui_updater_t *updater,
                                                ui_widget_t *w)
{
        size_t total = 0, count;
        bool found = false;
        ui_rect_t rect, visible_rect;
        ui_widget_t *child, *parent;
        list_node_t *node, *next;

        rect = w->padding_box;
        if (rect.width < 1 &&
            w->computed_style.type_bits.width == CSS_WIDTH_AUTO) {
                rect.width = w->parent->padding_box.width;
        }
        if (rect.height < 1 &&
            w->computed_style.type_bits.height == CSS_HEIGHT_AUTO) {
                rect.height = w->parent->padding_box.height;
        }
        for (child = w, parent = w->parent; parent;
             child = parent, parent = parent->parent) {
                if (child == w) {
                        continue;
                }
                rect.x += child->padding_box.x;
                rect.y += child->padding_box.y;
                ui_rect_correct(&rect, parent->padding_box.width,
                                parent->padding_box.height);
        }
        visible_rect = rect;
        rect = w->padding_box;
        ui_widget_get_offset(w, NULL, &rect.x, &rect.y);
        if (!ui_rect_overlap(&visible_rect, &rect, &visible_rect)) {
                return 0;
        }
        visible_rect.x -= w->padding_box.x;
        visible_rect.y -= w->padding_box.y;
        for (node = w->children.head.next; node; node = next) {
                child = node->data;
                next = node->next;
                if (!ui_rect_overlap(&visible_rect, &child->border_box,
                                     &rect)) {
                        if (found) {
                                break;
                        }
                        continue;
                }
                found = true;
                count = ui_updater_update_widget(updater, child);
                if (ui_widget_has_update(child)) {
                        w->update.should_update_children = true;
                }
                total += count;
                node = next;
        }
        return total;
}

static size_t ui_updater_update_children(ui_updater_t *updater, ui_widget_t *w)
{
        clock_t msec = 0;
        ui_widget_t *child;
        ui_widget_rules_t *rules;
        list_node_t *node, *next;
        size_t total = 0, update_count = 0, count;

        node = w->children.head.next;
        rules = w->extra ? &w->extra->rules : NULL;
        if (rules) {
                msec = clock();
                if (rules->only_on_visible) {
                        if (!ui_widget_in_viewport(w)) {
                                DEBUG_MSG("%s %s: is not visible\n", w->type,
                                          w->id);
                                return 0;
                        }
                }
                DEBUG_MSG("%s %s: is visible\n", w->type, w->id);
                if (rules->first_update_visible_children) {
                        total += ui_widget_update_visible_children(updater, w);
                        DEBUG_MSG("first update visible children "
                                  "count: %zu\n",
                                  total);
                }
                if (!w->update.should_update_children) {
                        return 0;
                }
        }
        while (node) {
                child = node->data;
                next = node->next;
                count = ui_updater_update_widget(updater, child);
                if (ui_widget_has_update(child)) {
                        w->update.should_update_children = true;
                }
                total += count;
                node = next;
                if (!rules || rules->max_update_children_count == 0) {
                        continue;
                }
                if (count > 0) {
                        w->extra->update_progress =
                            y_max(child->index, w->extra->update_progress);
                        if (w->extra->update_progress >
                            w->stacking_context.length) {
                                w->extra->update_progress = child->index;
                        }
                        update_count += 1;
                }
                if (rules->max_update_children_count > 0) {
                        if (update_count >=
                            (size_t)rules->max_update_children_count) {
                                w->update.should_update_children = true;
                                break;
                        }
                }
                if (update_count < w->extra->default_max_update_count) {
                        continue;
                }
                w->update.should_update_children = true;
                msec = (clock() - msec);
                if (msec < 1) {
                        w->extra->default_max_update_count += 128;
                        continue;
                }
                w->extra->default_max_update_count =
                    update_count * CLOCKS_PER_SEC / 120 / msec;
                if (w->extra->default_max_update_count < 1) {
                        w->extra->default_max_update_count = 32;
                }
                break;
        }
        if (rules) {
                if (!w->update.should_update_children) {
                        w->extra->update_progress = w->stacking_context.length;
                }
                if (rules->on_update_progress) {
                        rules->on_update_progress(w, w->extra->update_progress);
                }
        }
        return total;
}

static void ui_widget_reset_size(ui_widget_t *w)
{
        css_computed_style_t *src = &w->specified_style;
        css_computed_style_t *dest = &w->computed_style;

        CSS_COPY_LENGTH(dest, src, width);
        CSS_COPY_LENGTH(dest, src, min_width);
        CSS_COPY_LENGTH(dest, src, max_width);
        CSS_COPY_LENGTH(dest, src, padding_left);
        CSS_COPY_LENGTH(dest, src, padding_right);
        CSS_COPY_LENGTH(dest, src, height);
        CSS_COPY_LENGTH(dest, src, min_height);
        CSS_COPY_LENGTH(dest, src, max_height);
        CSS_COPY_LENGTH(dest, src, padding_top);
        CSS_COPY_LENGTH(dest, src, padding_bottom);
        CSS_COPY_LENGTH(dest, src, flex_basis);
}

static void ui_widget_update_size(ui_widget_t *w)
{
        ui_resizer_t resizer;
        ui_sizehint_t hint = { 0 };
        float available_width = 0;
        int width = (int)(w->outer_box.width * 64.f);
        int height = (int)(w->outer_box.height * 64.f);
        bool intrinsic_width;
        bool auto_width;

        ui_widget_reset_size(w);
        /* 自动宽度的 flex/inline-block 容器在自身回流时得到的就是内在宽，
         * 即使父级同时记录了宽度约束，也应刷新 unconstrained_*，否则动态
         * 内容变化后会继续复用旧的内在宽度。 */
        auto_width = !IS_CSS_FIXED_LENGTH(&w->computed_style, width);
        intrinsic_width = auto_width && (ui_widget_has_flex_display(w) ||
                                         w->computed_style.type_bits.display ==
                                             CSS_DISPLAY_INLINE_BLOCK);
        ui_widget_compute_style(w);
        ui_widget_update_box_size(w);
        ui_widget_reflow_with_resizer(w, &resizer);
        w->max_content_width = w->content_box.width;
        w->max_content_height = w->content_box.height;
        /* 仅有有效宽度约束时才更新内在尺寸缓存，避免 used size 污染；
         * flex/inline-block 的自动宽回流是例外，其宽度本身就是内在宽。
         * 叶子 sizehint 部件需要按无约束 sizehint 刷新，否则内容变化后
         * 会继续用旧约束下折行的宽度。 */
        if (auto_width && ui_widget_has_sizehint(w)) {
                ui_widget_get_unconstrained_sizehint(w, &hint);
                if (ui_widget_sizehint_is_exact(w)) {
                        w->unconstrained_content_width = hint.max_width;
                        w->unconstrained_content_height = hint.max_height;
                } else {
                        w->unconstrained_content_width =
                            y_max(w->content_box.width, hint.max_width);
                        w->unconstrained_content_height =
                            y_max(w->content_box.height, hint.max_height);
                }
        } else if (intrinsic_width ||
                   !ui_widget_get_available_width(w, &available_width)) {
                w->unconstrained_content_width = w->content_box.width;
                w->unconstrained_content_height = w->content_box.height;
        }
        if (ui_widget_has_flex_column_direction(w)) {
                w->min_content_width = resizer.min_cross_size;
                w->min_content_height = resizer.min_main_size;
        } else {
                w->min_content_width = resizer.min_main_size;
                w->min_content_height = resizer.min_cross_size;
        }
        if (w->parent && ui_widget_in_layout_flow(w)) {
                if (width != (int)(w->outer_box.width * 64.f) ||
                    height != (int)(w->outer_box.height * 64.f)) {
                        ui_widget_request_reflow(w->parent);
                }
        } else {
                ui_widget_update_box_position(w);
        }
}

static uint64_t ui_update_frame;
static bool ui_has_deferred_updates;

size_t ui_updater_update_widget(ui_updater_t *updater, ui_widget_t *w)
{
        int64_t t = 0;
        size_t count = 0;
        bool profile = ui_profile_enabled();
        ui_style_diff_t style_diff = { 0 };

        if (updater->refresh_all) {
                w->update.should_update_children = true;
                w->update.should_refresh_style = true;
                w->update.should_reflow = true;
        }
#ifdef UI_DEBUG_ENABLED
        {
                UI_WIDGET_STR(w, str);
                UI_DEBUG_MSG(
                    "%s: %s: begin, updateSelf?=%d, updateStyle?=%d, reflow?=%d"
                    "updateChildren?=%d",
                    __FUNCTION__, str, ui_widget_has_update(w),
                    w->update.should_update_style, w->update.should_reflow,
                    w->update.should_update_children);
        }
#endif
        if (ui_widget_has_update(w)) {
                count = 1;
                w->update.update_frame = ui_update_frame;
                if (w->proto && w->proto->update) {
                        w->proto->update(w, UI_TASK_BEFORE_UPDATE);
                }
                if (w->update.should_refresh_style) {
                        if (profile) {
                                t = y_gettime();
                        }
                        ui_widget_match_style(w);
                        w->update.should_update_style = true;
                        if (w->proto && w->proto->update) {
                                w->proto->update(w, UI_TASK_REFRESH_STYLE);
                        }
                        if (profile) {
                                ui_profile.match_style += y_gettime() - t;
                                ui_profile.match_count++;
                        }
                }
                if (w->update.should_update_style) {
                        if (profile) {
                                t = y_gettime();
                        }
                        ui_style_diff_init(&style_diff, w);
                        if (!updater->refresh_all) {
                                ui_style_diff_begin(&style_diff, w);
                        }
#ifdef UI_DEBUG_ENABLED
                        if (ui_widget_has_class(w, "debug")) {
                                UI_WIDGET_STR(w, str);
                                UI_WIDGET_SIZE_STR(w, size_str);
                                UI_DEBUG_MSG("%s: %s: size=%s, change (%g, %g) "
                                             "=> (%g, %g)",
                                             __FUNCTION__, str, size_str,
                                             style_diff.padding_box.width,
                                             style_diff.padding_box.height,
                                             w->padding_box.width,
                                             w->padding_box.height);
                        }
#endif
                        ui_widget_update_style(w);
                        if (updater->refresh_all ||
                            ui_style_diff_has_layout_change(&style_diff, w)) {
                                ui_widget_update_box_size(w);
                        }
                        ui_widget_update_box_position(w);
                        ui_style_diff_end(&style_diff, w);
                        /* box-shadow and text decoration overflow also grow the
                         * canvas box without changing the layout size. */
                        ui_widget_update_canvas_box(w);
                        if (w->proto && w->proto->update) {
                                w->proto->update(w, UI_TASK_UPDATE_STYLE);
                        }
                        if (profile) {
                                ui_profile.update_style += y_gettime() - t;
                                ui_profile.style_count++;
                        }
                }
                ui_widget_add_state(w, UI_WIDGET_STATE_UPDATED);
                if (w->proto && w->proto->update) {
                        w->proto->update(w, UI_TASK_AFTER_UPDATE);
                }
        }
#ifdef UI_DEBUG_ENABLED
        {
                UI_WIDGET_STR(w, str);
                UI_WIDGET_SIZE_STR(w, size_str);
                UI_DEBUG_MSG(
                    "%s: %s: updatedSelf, size=%s, content_box_size=(%g, %g)",
                    __FUNCTION__, str, size_str, w->content_box.width,
                    w->content_box.height);
                ui_debug_msg_indent++;
        }
#endif
        if (w->update.should_update_children) {
                count += ui_updater_update_children(updater, w);
        }
        if (w->update.should_reflow) {
                if (profile) {
                        t = y_gettime();
                }
                ui_widget_update_size(w);
                if (profile) {
                        ui_profile.reflow += y_gettime() - t;
                        ui_profile.reflow_count++;
                }
        }
        ui_widget_update_stacking_context(w);
#ifdef UI_DEBUG_ENABLED
        ui_debug_msg_indent--;
        {
                UI_WIDGET_STR(w, str);
                UI_DEBUG_MSG("%s: %s: end", __FUNCTION__, str);
        }
#endif
        return count;
}

static void ui_process_mutations(ui_widget_t *w)
{
        ui_mutation_record_t *record;
        ui_mutation_record_type_t type = UI_MUTATION_RECORD_TYPE_PROPERTIES;

        if (w->parent) {
                if (w->parent->rendering.dirty_rect_type !=
                        UI_DIRTY_RECT_TYPE_FULL &&
                    (!ui_rect_is_equal(&w->border_box,
                                       &w->update.border_box_backup) ||
                     !ui_rect_is_equal(&w->canvas_box,
                                       &w->update.canvas_box_backup))) {
                        w->rendering.dirty_rect_type = UI_DIRTY_RECT_TYPE_FULL;
                        ui_widget_expose_dirty_rect(w);
                        ui_widget_mark_dirty_rect(w->parent,
                                                  &w->update.canvas_box_backup,
                                                  UI_BOX_TYPE_PADDING_BOX);
                }
        } else if (w->rendering.dirty_rect_type != UI_DIRTY_RECT_TYPE_FULL &&
                   (!ui_rect_is_equal(&w->border_box,
                                      &w->update.border_box_backup) ||
                    !ui_rect_is_equal(&w->canvas_box,
                                      &w->update.canvas_box_backup))) {
                w->rendering.dirty_rect_type = UI_DIRTY_RECT_TYPE_FULL;
                ui_widget_expose_dirty_rect(w);
        }
        if (w->update.should_update_children || w->update.should_reflow) {
                ui_widget_each(w, (ui_widget_cb)ui_process_mutations, NULL);
        }
        if (w->update.update_frame == ui_update_frame ||
            !ui_widget_has_update(w)) {
                w->update.should_update_self = false;
                w->update.should_update_style = false;
                w->update.should_refresh_style = false;
                w->update.should_update_children = false;
                w->update.should_reflow = false;
        } else {
                /* The widget gained pending work after the updater passed it
                 * (e.g. it was appended or moved during this update). Keep the
                 * flags and re-request ancestors after this pass so the next
                 * frame can process it instead of silently dropping it. */
                ui_has_deferred_updates = true;
        }
        ui_widget_add_state(w, UI_WIDGET_STATE_LAYOUTED);
        if (ui_widget_has_observer(w, type)) {
                if (w->update.border_box_backup.x != w->border_box.x) {
                        record = ui_mutation_record_create(w, type);
                        record->property_name = y_strdup("x");
                        ui_widget_add_mutation_record(w, record);
                        ui_mutation_record_destroy(record);
                }
                if (w->update.border_box_backup.y != w->border_box.y) {
                        record = ui_mutation_record_create(w, type);
                        record->property_name = y_strdup("y");
                        ui_widget_add_mutation_record(w, record);
                        ui_mutation_record_destroy(record);
                }
                if (w->update.border_box_backup.width != w->border_box.width) {
                        record = ui_mutation_record_create(w, type);
                        record->property_name = y_strdup("width");
                        ui_widget_add_mutation_record(w, record);
                        ui_mutation_record_destroy(record);
                }
                if (w->update.border_box_backup.height !=
                    w->border_box.height) {
                        record = ui_mutation_record_create(w, type);
                        record->property_name = y_strdup("height");
                        ui_widget_add_mutation_record(w, record);
                        ui_mutation_record_destroy(record);
                }
        }
        w->update.canvas_box_backup = w->canvas_box;
        w->update.border_box_backup = w->border_box;
}

static void ui_restore_pending_updates(ui_widget_t *w, void *arg)
{
        if (ui_widget_has_update(w)) {
                ui_widget_request_update(w);
        }
}

ui_updater_t *ui_updater_create(void)
{
        ui_updater_t *updater = malloc(sizeof(ui_updater_t));

        updater->refresh_all = true;
        updater->metrics = ui_metrics;
        updater->node.data = updater;
        updater->node.prev = updater->node.next = NULL;
        list_append_node(&ui_updaters, &updater->node);
        return updater;
}

void ui_updater_destroy(ui_updater_t *updater)
{
        list_unlink(&ui_updaters, &updater->node);
        free(updater);
}

void ui_updater_update(ui_updater_t *updater, ui_widget_t *root)
{
        int64_t t0 = 0, t1 = 0, t2 = 0, t3 = 0, t4 = 0;
        size_t changed = 0;
        bool profile = ui_profile_enabled();

        if (profile) {
                memset(&ui_profile, 0, sizeof(ui_profile));
                t0 = y_gettime();
        }
        ui_update_frame++;
        ui_has_deferred_updates = false;
        if (memcmp(&ui_metrics, &updater->metrics, sizeof(ui_metrics_t))) {
                updater->refresh_all = true;
                root->rendering.dirty_rect_type = UI_DIRTY_RECT_TYPE_FULL;
        }
        ui_process_image_events();
        ui_process_events();
        if (profile) {
                t1 = y_gettime();
        }
        changed = ui_updater_update_widget(updater, root);
        ui_widget_image_update_visibility();
        updater->metrics = ui_metrics;
        updater->refresh_all = false;
        if (profile) {
                t2 = y_gettime();
        }
        ui_process_mutations(root);
        if (ui_has_deferred_updates) {
                if (ui_widget_has_update(root)) {
                        ui_widget_request_update(root);
                }
                ui_widget_each(root, ui_restore_pending_updates, NULL);
        }
        ui_process_mutation_observers();
        ui_process_events();
        if (profile) {
                t3 = y_gettime();
        }
        ui_clear_trash();
        if (profile) {
                t4 = y_gettime();
                logger_info("[profile] ui_update #%llu total=%lldms "
                            "events=%lldms tree=%lldms tail=%lldms "
                            "trash=%lldms changed=%zu match=%lldms(%zu) "
                            "hash=%lldms select=%lldms hit=%zu miss=%zu "
                            "nohash=%zu style=%lldms(%zu) reflow=%lldms(%zu)\n",
                            (unsigned long long)ui_update_frame, t4 - t0,
                            t1 - t0, t2 - t1, t3 - t2, t4 - t3, changed,
                            ui_profile.match_style, ui_profile.match_count,
                            ui_profile.hash, ui_profile.select_style,
                            ui_profile.cache_hit, ui_profile.cache_miss,
                            ui_profile.no_hash, ui_profile.update_style,
                            ui_profile.style_count, ui_profile.reflow,
                            ui_profile.reflow_count);
        }
}

void ui_update(void)
{
        ui_updater_update(ui_default_updater, ui_root());
}

size_t ui_widget_update(ui_widget_t *w)
{
        return ui_updater_update_widget(ui_default_updater, w);
}

void ui_refresh_style(void)
{
        list_node_t *node;

        ui_style_cache_reset();
        for (list_each(node, &ui_updaters)) {
                ((ui_updater_t *)node->data)->refresh_all = true;
        }
}

void ui_init_updater(void)
{
        static dict_type_t type;

        type.val_dup = NULL;
        type.key_dup = ui_style_dict_string_key_dup;
        type.key_compare = ui_style_dict_string_key_compare;
        type.hash_function = ui_style_dict_hash;
        type.key_destructor = ui_style_dict_string_key_free;
        /* The matched style objects are owned by the CSS selector cache. */
        type.val_destructor = NULL;
        ui_style_cache = dict_create(&type, NULL);

        dict_init_string_copy_key_type(&ui_ancestor_set_type);
        dict_init_string_copy_key_type(&ui_ancestor_cache_type);
        ui_ancestor_cache_type.val_destructor = ui_style_deps_destroy;
        ui_ancestor_cache = dict_create(&ui_ancestor_cache_type, NULL);

        dict_init_string_copy_key_type(&ui_selector_name_set_type);
        dict_init_string_copy_key_type(&ui_selector_names_cache_type);
        ui_selector_names_cache_type.val_destructor = ui_name_set_destroy;
        ui_selector_names_cache =
            dict_create(&ui_selector_names_cache_type, NULL);

        list_create(&ui_updaters);
        ui_default_updater = ui_updater_create();
}

void ui_destroy_updater(void)
{
        dict_destroy(ui_style_cache);
        dict_destroy(ui_ancestor_cache);
        dict_destroy(ui_selector_names_cache);
        list_destroy_ex(&ui_updaters, free, false);
        ui_style_cache = NULL;
        ui_ancestor_cache = NULL;
        ui_selector_names_cache = NULL;
}
