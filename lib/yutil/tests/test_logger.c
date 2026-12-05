#include <stdint.h>
#include <wchar.h>
#include "thread.h"
#include "test.h"
#include "libtest.h"
#include "yutil/keywords.h"
#include "yutil/logger.h"

#define LOGGER_TEST_WORKERS 8
#define LOGGER_TEST_MESSAGES 1000

#ifdef _WIN32
#include <windows.h>
static void win32_logger_log(const char *str)
{
        OutputDebugStringA(str);
}

static void win32_logger_log_w(const wchar_t *wcs)
{
        OutputDebugStringW(wcs);
}

#endif

static void test_logger_set_level(void)
{
        logger_set_level(LOGGER_LEVEL_OFF);
        logger_set_level(LOGGER_LEVEL_ERROR);
        logger_set_level(LOGGER_LEVEL_WARNING);
        logger_set_level(LOGGER_LEVEL_INFO);
        logger_set_level(LOGGER_LEVEL_DEBUG);
        logger_set_level(LOGGER_LEVEL_ALL);
        it_b("logger_set_level() should work", 1, true);
}

static void test_logger_log(void)
{
        int len = 0;
        len = logger_log(LOGGER_LEVEL_ALL, "test\n");
        // logger_info("test i\n");
        // logger_debug("test d\n");
        // logger_warning("test w\n");
        // logger_error("test e\n");
        it_b("logger_log() should work", len == 5, true);
}
static void test_logger_log_w(void)
{
        int len = 0;
        len = logger_log_w(LOGGER_LEVEL_ALL, L"test\n");
        logger_info_w(L"test i\n");
        logger_debug_w(L"test d\n");
        logger_warning_w(L"test w\n");
        logger_error_w(L"test e\n");
        it_b("logger_log_w() should work", len == 5, true);
}

static thread_mutex_t concurrent_mutex;
static int concurrent_count;

static void concurrent_handler(const char *str)
{
        (void)str;
        thread_mutex_lock(&concurrent_mutex);
        ++concurrent_count;
        thread_mutex_unlock(&concurrent_mutex);
}

static void concurrent_worker(void *arg)
{
        int i;
        int id = (int)(intptr_t)arg;

        for (i = 0; i < LOGGER_TEST_MESSAGES; ++i) {
                logger_log(LOGGER_LEVEL_INFO, "worker %d message %d\n", id, i);
        }
}

/* Logging must not lose or corrupt messages when several worker threads log
 * at the same time. The handler counts deliveries, so a broken shared buffer
 * would show up as a missing message or a crash. */
static void test_logger_concurrent(void)
{
        int i;
        thread_t threads[LOGGER_TEST_WORKERS];

        thread_mutex_init(&concurrent_mutex);
        concurrent_count = 0;
        logger_set_level(LOGGER_LEVEL_ALL);
        logger_set_handler(concurrent_handler);
        for (i = 0; i < LOGGER_TEST_WORKERS; ++i) {
                thread_create(&threads[i], concurrent_worker,
                              (void *)(intptr_t)i);
        }
        for (i = 0; i < LOGGER_TEST_WORKERS; ++i) {
                thread_join(threads[i], NULL);
        }
        it_b("concurrent logging should deliver every message", 1,
             concurrent_count == LOGGER_TEST_WORKERS * LOGGER_TEST_MESSAGES);
        logger_set_handler(NULL);
        thread_mutex_destroy(&concurrent_mutex);
}

void test_logger(void)
{
        test_logger_set_level();
        test_logger_log();
#ifdef _WIN32
        logger_set_handler(win32_logger_log);
        it_b("logger_set_handler() should work", 1, true);

        logger_set_handler_w(win32_logger_log_w);
        it_b("logger_set_handler_w() should work", 1, true);
#endif
        test_logger_log_w();
        test_logger_concurrent();
}
