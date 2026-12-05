/* logger.c -- Logger module
 *
 * Copyright (c) 2018, Liu chao <lc-soft@live.cn>
 * Copyright (c) 2021, Li Zihao <yidianyiko@foxmail.com>
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 *   * Redistributions of source code must retain the above copyright notice,
 *     this list of conditions and the following disclaimer.
 *   * Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 *   * Neither the name of LCUI nor the names of its contributors may be used
 *     to endorse or promote products derived from this software without
 *     specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 */

#include <stdio.h>
#include <stdarg.h>
#include <wchar.h>
#include "yutil/keywords.h"
#include "yutil/logger.h"

#define BUFFER_SIZE 2048

struct logger_t {
        void (*handler)(const char *);
        void (*handler_w)(const wchar_t *);
        logger_level_e level;
};

typedef struct logger_t logger_t;

static logger_t logger = { 0 };

/* Level and handlers are configuration state: set them during startup, before
 * worker threads begin logging. */
void logger_set_level(logger_level_e level)
{
        logger.level = level;
}

/* Each call formats into its own stack buffer and performs a single stdio
 * call. stdio already serializes calls on the same stream, so worker threads
 * can log concurrently without a logger-owned mutex or shared buffer list.
 *
 * A custom handler is invoked concurrently from every logging thread; it must
 * be thread-safe itself. */
int logger_log(logger_level_e level, const char *fmt, ...)
{
        int len;
        va_list args;
        char buffer[BUFFER_SIZE];

        if (level < logger.level) {
                return 0;
        }
        buffer[0] = 0;
        va_start(args, fmt);
        len = vsnprintf(buffer, BUFFER_SIZE, fmt, args);
        va_end(args);
        buffer[BUFFER_SIZE - 1] = 0;

        if (logger.handler) {
                logger.handler(buffer);
        } else {
                printf("%s", buffer);
        }
        return len;
}

int logger_log_w(logger_level_e level, const wchar_t *fmt, ...)
{
        int len;
        va_list args;
        wchar_t buffer[BUFFER_SIZE];

        if (level < logger.level) {
                return 0;
        }
        buffer[0] = 0;
        va_start(args, fmt);
        len = vswprintf(buffer, BUFFER_SIZE, fmt, args);
        va_end(args);
        buffer[BUFFER_SIZE - 1] = 0;

        if (logger.handler_w) {
                logger.handler_w(buffer);
        } else {
                wprintf(L"%s", buffer);
        }
        return len;
}

void logger_set_handler(void (*handler)(const char *))
{
        logger.handler = handler;
}

void logger_set_handler_w(void (*handler)(const wchar_t *))
{
        logger.handler_w = handler;
}
