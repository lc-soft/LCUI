/*
 * tests/integration/test_style_cache.c
 *
 * Copyright (c) 2026, Liu Chao <hello@lcui.dev> All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * This file is part of LCUI, distributed under the MIT License found
 * in the LICENSE.TXT file in the root directory of this source tree.
 */

/*
 * The UI layer shares matched styles between widgets whose selector inputs
 * are equivalent. A parent class must participate in the cache key only when
 * some loaded rule actually uses it as an ancestor selector.
 */

#include <LCUI.h>
#include <ctest-custom.h>

static ui_widget_t *create_outer(const char *class_name)
{
        ui_widget_t *w = ui_create_widget(NULL);

        ui_widget_add_class(w, class_name);
        return w;
}

static ui_widget_t *create_child(void)
{
        ui_widget_t *w = ui_create_widget("text");

        ui_widget_add_class(w, "sc-child");
        ui_text_set_content(w, "child");
        return w;
}

static void destroy_tree(ui_widget_t *outer)
{
        ui_widget_destroy(outer);
        ui_clear_trash();
}

static void test_shared_hash_without_ancestor_rule(void)
{
        ui_widget_t *outer_a = create_outer("sc-outer-a");
        ui_widget_t *outer_b = create_outer("sc-outer-b");
        ui_widget_t *child_a = create_child();
        ui_widget_t *child_b = create_child();

        ui_load_css_string(".sc-child { color: #ff0000; }", "sc-shared");
        ui_widget_append(outer_a, child_a);
        ui_widget_append(outer_b, child_b);
        ui_widget_append(ui_root(), outer_a);
        ui_widget_append(ui_root(), outer_b);
        ui_update();

        ctest_equal_bool(
            "should share the matched style when no ancestor rule exists",
            child_a->matched_style == child_b->matched_style, true);

        destroy_tree(outer_a);
        destroy_tree(outer_b);
        ui_unload_css_string("sc-shared");
}

static void test_distinct_hash_with_ancestor_rule(void)
{
        ui_widget_t *outer_a = create_outer("sc-outer-a");
        ui_widget_t *outer_b = create_outer("sc-outer-b");
        ui_widget_t *child_a = create_child();
        ui_widget_t *child_b = create_child();

        ui_load_css_string(".sc-outer-a .sc-child { color: #ff0000; }",
                           "sc-ancestor");
        ui_widget_append(outer_a, child_a);
        ui_widget_append(outer_b, child_b);
        ui_widget_append(ui_root(), outer_a);
        ui_widget_append(ui_root(), outer_b);
        ui_update();

        ctest_equal_bool(
            "should keep different cache keys when an ancestor rule exists",
            child_a->hash != child_b->hash, true);
        ctest_equal_bool(
            "should not share the matched style when an ancestor rule exists",
            child_a->matched_style != child_b->matched_style, true);

        destroy_tree(outer_a);
        destroy_tree(outer_b);
        ui_unload_css_string("sc-ancestor");
}

static void test_theme_ancestor_participates_in_hash(void)
{
        ui_widget_t *outer_a = create_outer("sc-outer-a");
        ui_widget_t *outer_b = create_outer("sc-outer-b");
        ui_widget_t *child_a = create_child();
        ui_widget_t *child_b = create_child();

        ui_widget_add_class(outer_a, "sc-dark");
        ui_load_css_string(".sc-dark .sc-child { color: #ff0000; }",
                           "sc-theme");
        ui_widget_append(outer_a, child_a);
        ui_widget_append(outer_b, child_b);
        ui_widget_append(ui_root(), outer_a);
        ui_widget_append(ui_root(), outer_b);
        ui_update();

        ctest_equal_bool(
            "should include theme ancestors used by descendent rules",
            child_a->hash != child_b->hash, true);
        ctest_equal_bool(
            "should apply the dark rule only to the dark subtree",
            child_a->computed_style.color == css_color(255, 0xff, 0x00, 0x00),
            true);

        destroy_tree(outer_a);
        destroy_tree(outer_b);
        ui_unload_css_string("sc-theme");
}

static void test_reload_invalidates_style_cache(void)
{
        ui_widget_t *outer = create_outer("sc-outer");
        ui_widget_t *child = create_child();

        ui_load_css_string(".sc-child { color: #ff0000; }", "sc-reload-1");
        ui_widget_append(outer, child);
        ui_widget_append(ui_root(), outer);
        ui_update();

        ctest_equal_bool(
            "should apply the first declaration",
            child->computed_style.color == css_color(255, 0xff, 0x00, 0x00),
            true);

        ui_load_css_string(".sc-child { color: #0000ff; }", "sc-reload-2");
        ui_update();

        ctest_equal_bool(
            "should apply the reloaded declaration",
            child->computed_style.color == css_color(255, 0x00, 0x00, 0xff),
            true);

        destroy_tree(outer);
        ui_unload_css_string("sc-reload-1");
        ui_unload_css_string("sc-reload-2");
}

void test_style_cache(void)
{
        lcui_init();

        ctest_describe("style cache shared subtrees",
                       test_shared_hash_without_ancestor_rule);
        ctest_describe("style cache ancestor rule",
                       test_distinct_hash_with_ancestor_rule);
        ctest_describe("style cache theme ancestor",
                       test_theme_ancestor_participates_in_hash);
        ctest_describe("style cache reload",
                       test_reload_invalidates_style_cache);

        lcui_destroy();
}
