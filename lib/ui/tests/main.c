#include <ctest.h>
#include "ui_image_loader.h"

extern void test_image_target(void);
extern void test_image_cache(void);
extern void test_image_loader(void);
extern void test_image_probe(void);

static const ctest_suite_t suites[] = {
        { "image/target", test_image_target },
        { "image/cache", test_image_cache },
        { "image/loader", test_image_loader },
        { "image/probe", test_image_probe },
        { NULL, NULL },
};

int main(int argc, char **argv)
{
        int ret;

        if (ctest_parse_args(argc, argv) != 0) {
                return 1;
        }
        ret = ctest_run_suites(suites);
        ui_image_loader_destroy();
        return ret;
}
