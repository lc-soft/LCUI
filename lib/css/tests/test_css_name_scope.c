/*
 * lib/css/tests/test_css_name_scope.c
 *
 * Copyright (c) 2026, Liu Chao <hello@lcui.dev> All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * This file is part of LCUI, distributed under the MIT License found
 * in the LICENSE.TXT file in the root directory of this source tree.
 */

#include <css.h>
#include <ctest.h>
#include "test.h"

static void add_rule(const char *selector, const char *space)
{
        css_selector_t *s = css_selector_create(selector);
        css_style_decl_t *style = css_style_decl_create();

        css_add_style_decl(s, style, space);
        css_style_decl_destroy(style);
        css_selector_destroy(s);
}

static void test_class_scope(void)
{
        add_rule(".album .thumb", "name-scope-class");

        ctest_equal_bool("should mark album as an ancestor class",
                         !!(css_selector_name_scope(CSS_NAME_CLASS, "album") &
                            CSS_SELECTOR_NAME_ANCESTOR),
                         true);
        ctest_equal_bool("should not mark album as a self class",
                         !!(css_selector_name_scope(CSS_NAME_CLASS, "album") &
                            CSS_SELECTOR_NAME_SELF),
                         false);
        ctest_equal_bool("should mark thumb as a self class",
                         !!(css_selector_name_scope(CSS_NAME_CLASS, "thumb") &
                            CSS_SELECTOR_NAME_SELF),
                         true);
        ctest_equal_bool("should not mark thumb as an ancestor class",
                         !!(css_selector_name_scope(CSS_NAME_CLASS, "thumb") &
                            CSS_SELECTOR_NAME_ANCESTOR),
                         false);
        ctest_equal_int("should ignore unused class names",
                        (int)css_selector_name_scope(CSS_NAME_CLASS, "missing"),
                        0);
}

static void test_status_scope(void)
{
        add_rule(".album:active .thumb:hover", "name-scope-status");

        ctest_equal_bool("should mark active as an ancestor status",
                         !!(css_selector_name_scope(CSS_NAME_STATUS, "active") &
                            CSS_SELECTOR_NAME_ANCESTOR),
                         true);
        ctest_equal_bool("should mark hover as a self status",
                         !!(css_selector_name_scope(CSS_NAME_STATUS, "hover") &
                            CSS_SELECTOR_NAME_SELF),
                         true);
        ctest_equal_bool("should not mark hover as an ancestor status",
                         !!(css_selector_name_scope(CSS_NAME_STATUS, "hover") &
                            CSS_SELECTOR_NAME_ANCESTOR),
                         false);
}

static void test_compound_scope(void)
{
        add_rule(".album.photo .thumb", "name-scope-compound");

        ctest_equal_bool(
            "should index every class in an ancestor compound",
            !!(css_selector_name_scope(CSS_NAME_CLASS, "album") &
               CSS_SELECTOR_NAME_ANCESTOR) &&
                !!(css_selector_name_scope(CSS_NAME_CLASS, "photo") &
                   CSS_SELECTOR_NAME_ANCESTOR),
            true);
}

static void test_remove_scope(void)
{
        add_rule(".removed-ancestor .removed-self", "name-scope-remove");
        ctest_equal_int("should remove indexed rules",
                        (int)css_remove_style_rules("name-scope-remove"), 1);
        ctest_equal_int(
            "should clear ancestor scope after removal",
            (int)css_selector_name_scope(CSS_NAME_CLASS, "removed-ancestor"),
            0);
        ctest_equal_int(
            "should clear self scope after removal",
            (int)css_selector_name_scope(CSS_NAME_CLASS, "removed-self"), 0);
}

void test_css_name_scope(void)
{
        ctest_describe("css name scope", test_class_scope);
        ctest_describe("css status name scope", test_status_scope);
        ctest_describe("css compound name scope", test_compound_scope);
        ctest_describe("css name scope removal", test_remove_scope);
        css_remove_style_rules("name-scope-class");
        css_remove_style_rules("name-scope-status");
        css_remove_style_rules("name-scope-compound");
}
