/*
 * lib/css/include/css/library.h: -- CSS library operation module.
 *
 * Copyright (c) 2022-2026, Liu chao <lc-soft@live.cn> All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * This file is part of LCUI, distributed under the MIT License found
 * in the LICENSE.TXT file in the root directory of this source tree.
 */

#ifndef LIBCSS_INCLUDE_CSS_LIBRARY_H
#define LIBCSS_INCLUDE_CSS_LIBRARY_H

#include "common.h"
#include "types.h"

LIBCSS_BEGIN_DECLS

LIBCSS_PUBLIC int css_add_style_decl(css_selector_t *selector,
                                     const css_style_decl_t *in_ss,
                                     const char *space);

/**
 * 从指定组中查找样式表
 * @param[in] group 组号
 * @param[in] name 选择器结点名称，若为 NULL，则根据选择器结点生成名称
 * @param[in] s 选择器
 * @param[out] list 找到的样式表列表，按照权重从大到小排序
 */
LIBCSS_PUBLIC int css_query_selector_from_group(int group, const char *name,
                                                const css_selector_t *s,
                                                list_t *list);

/**
 * Collect the ancestor compound selector names that may affect a widget
 * whose rightmost compound selector is `node`.
 *
 * The result is a deduplicated list of strings copied into `names`. It is
 * used by the UI layer to decide which ancestors must participate in a
 * style cache key.
 */
LIBCSS_PUBLIC size_t css_selector_collect_ancestors(css_selector_node_t *node,
                                                    list_t *names);

typedef enum css_name_type {
        CSS_NAME_CLASS = 0,
        CSS_NAME_STATUS = 1,
} css_name_type_t;

#define CSS_SELECTOR_NAME_SELF 0x01
#define CSS_SELECTOR_NAME_ANCESTOR 0x02

/**
 * Return which selector scopes use the given class or status name.
 *
 * The result is a bitmask of CSS_SELECTOR_NAME_SELF and
 * CSS_SELECTOR_NAME_ANCESTOR. It is maintained incrementally while rules are
 * added and removed, so callers can cheaply skip style invalidation work for
 * names that no rule mentions.
 */
LIBCSS_PUBLIC unsigned css_selector_name_scope(css_name_type_t type,
                                               const char *name);

LIBCSS_INLINE int css_query_selector(const css_selector_t *s, list_t *list)
{
        return css_query_selector_from_group(0, NULL, s, list);
}

LIBCSS_PUBLIC void css_each_style_rule(void (*callback)(css_style_rule_t *,
                                                        const char *, void *),
                                       void *data);

/**
 * Remove every style rule loaded with the given source name.
 * @param[in] space The source name passed when the rules were added
 * @return Number of removed rules
 */
LIBCSS_PUBLIC size_t css_remove_style_rules(const char *space);

LIBCSS_PUBLIC css_style_decl_t *css_select_style(const css_selector_t *s);

LIBCSS_PUBLIC css_style_decl_t *css_select_style_with_cache(
    const css_selector_t *s);

LIBCSS_PUBLIC size_t css_get_groups_length(void);

LIBCSS_PUBLIC void css_init_library(void);

LIBCSS_PUBLIC void css_destroy_library(void);

LIBCSS_PUBLIC size_t css_print_style_rules(void);

LIBCSS_PUBLIC size_t css_style_rules_to_string(char *str, size_t max_len);

LIBCSS_END_DECLS

#endif
