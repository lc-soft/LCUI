/*
 * tests/integration/test_widget_data.c
 *
 * Copyright (c) 2026, Liu Chao <hello@lcui.dev> All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 *
 * This file is part of LCUI, distributed under the MIT License found
 * in the LICENSE.TXT file in the root directory of this source tree.
 */

#include <stdlib.h>
#include <string.h>
#include <LCUI.h>
#include <ctest-custom.h>

/* Component init code relies on freshly added widget data being zeroed.
 * Poison a freed block first so a plain malloc would reuse non-zero memory. */
static void test_widget_add_data_zeroed(void)
{
        enum { DATA_SIZE = 256 };
        ui_widget_t *w;
        ui_widget_prototype_t *proto;
        unsigned char *data;
        void *poison;
        size_t i;
        bool all_zero = true;

        lcui_init();
        proto = ui_create_widget_prototype("test-widget-data", NULL);
        w = ui_create_widget(NULL);
        /* Fill the allocator's same-size free list immediately before the
         * data allocation so a plain malloc would return poisoned bytes. */
        for (i = 0; i < 16; ++i) {
                poison = malloc(DATA_SIZE);
                if (poison) {
                        memset(poison, 0xFF, DATA_SIZE);
                        free(poison);
                }
        }
        data = ui_widget_add_data(w, proto, DATA_SIZE);
        if (data) {
                for (i = 0; i < DATA_SIZE; ++i) {
                        if (data[i] != 0) {
                                all_zero = false;
                                break;
                        }
                }
        }
        ctest_equal_bool("should return the data block", data != NULL, true);
        ctest_equal_bool("should zero-initialize widget data", all_zero, true);
        ui_widget_destroy(w);
        lcui_destroy();
}

void test_widget_data(void)
{
        ctest_describe("widget data zeroing", test_widget_add_data_zeroed);
}
