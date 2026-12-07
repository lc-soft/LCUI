/*
 * lib/ui/src/ui_widget_hash.c
 *
 * Copyright (c) 2023-2026, Liu Chao <hello@lcui.dev> All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * This file is part of LCUI, distributed under the MIT License found
 * in the LICENSE.TXT file in the root directory of this source tree.
 */

#include <string.h>
#include <yutil.h>
#include <css.h>
#include <ui/base.h>
#include <ui/hash.h>
#include "ui_updater.h"
#include "ui_widget_style.h"

void ui_widget_generate_self_hash(ui_widget_t *widget)
{
        unsigned hash = 1080;
        char fullname[CSS_SELECTOR_MAX_LEN];
        ui_style_deps_t *deps;
        ui_widget_t *w;

        if (!widget) {
                return;
        }
        ui_widget_selector_fullname(widget, fullname, sizeof(fullname));
        hash = y_strhash(hash, fullname);
        deps = ui_style_get_ancestor_dependencies(widget);
        for (w = widget->parent; w; w = w->parent) {
                if (ui_style_requires_ancestor(w, deps)) {
                        ui_widget_selector_fullname(w, fullname,
                                                    sizeof(fullname));
                        hash = y_strhash(hash, " ");
                        hash = y_strhash(hash, fullname);
                }
        }
        widget->hash = hash;
}

void ui_widget_generate_hash(ui_widget_t *w)
{
        list_node_t *node;

        ui_widget_generate_self_hash(w);
        for (list_each(node, &w->children)) {
                ui_widget_generate_hash(node->data);
        }
}

size_t ui_widget_export_hash(ui_widget_t *w, unsigned *hash_list, size_t len)
{
        size_t count = 0;
        ui_widget_t *child;

        child = w;
        if (hash_list) {
                child->hash = hash_list[count];
        }
        ++count;
        if (len > 0 && count >= len) {
                return count;
        }
        while (child->children.length > 0) {
                child = child->children.head.next->data;
        }
        while (child != w) {
                while (child->children.length > 0) {
                        child = child->children.head.next->data;
                }
                if (hash_list) {
                        child->hash = hash_list[count];
                }
                ++count;
                if (len > 0 && count >= len) {
                        break;
                }
                if (child->node.next) {
                        child = child->node.next->data;
                        continue;
                }
                do {
                        child = child->parent;
                        if (child == w) {
                                break;
                        }
                        if (child->node.next) {
                                child = child->node.next->data;
                                break;
                        }
                } while (1);
        }
        return count;
}

size_t ui_widget_import_hash(ui_widget_t *w, unsigned *hash_list, size_t maxlen)
{
        size_t count = 0;
        ui_widget_t *child;

        child = w;
        if (hash_list) {
                hash_list[count] = child->hash;
        }
        ++count;
        if (maxlen > 0 && count >= maxlen) {
                return count;
        }
        while (child->children.length > 0) {
                child = child->children.head.next->data;
        }
        while (child != w) {
                while (child->children.length > 0) {
                        child = child->children.head.next->data;
                }
                if (hash_list) {
                        hash_list[count] = child->hash;
                }
                ++count;
                if (maxlen > 0 && count >= maxlen) {
                        break;
                }
                if (child->node.next) {
                        child = child->node.next->data;
                        continue;
                }
                do {
                        child = child->parent;
                        if (child == w) {
                                break;
                        }
                        if (child->node.next) {
                                child = child->node.next->data;
                                break;
                        }
                } while (1);
        }
        return count;
}
