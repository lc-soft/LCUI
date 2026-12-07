/*
 * lib/ui/src/ui_updater.h
 *
 * Copyright (c) 2023-2026, Liu Chao <hello@lcui.dev> All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * This file is part of LCUI, distributed under the MIT License found
 * in the LICENSE.TXT file in the root directory of this source tree.
 */

#include <yutil.h>
#include <ui/types.h>

typedef struct ui_style_deps ui_style_deps_t;

void ui_init_updater(void);
void ui_destroy_updater(void);

/**
 * Return the cached set of ancestor compound selectors that may affect the
 * widget style, keyed by the widget own selector fullname.
 */
ui_style_deps_t *ui_style_get_ancestor_dependencies(ui_widget_t *widget);

/**
 * Check whether the ancestor widget can match any selector name required by
 * the dependency set.
 */
bool ui_style_requires_ancestor(ui_widget_t *ancestor, ui_style_deps_t *deps);
