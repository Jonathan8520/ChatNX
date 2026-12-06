// Single entry point for every offline suite.
//
// Usage:  chatnx_tests <png> <jpg> [suite ...]
// With no suite named, all of them run. run.sh supplies the asset paths.
#include "suites.h"
#include <cstdio>
#include <cstring>

int main(int argc, char** argv) {
    if (argc < 3) {
        printf("usage: chatnx_tests <png> <jpg> [json|kilo|catalog|history|util|store|i18n|image|speech ...]\n");
        return 2;
    }
    const char* png = argv[1];
    const char* jpg = argv[2];

    // Anything after the two assets selects individual suites.
    auto wanted = [&](const char* name) {
        if (argc <= 3) return true;
        for (int i = 3; i < argc; ++i)
            if (std::strcmp(argv[i], name) == 0) return true;
        return false;
    };

    int failed = 0;
    if (wanted("json"))    { printf("\n=== json ===\n");    failed += run_json()    ? 1 : 0; }
    if (wanted("kilo"))    { printf("\n=== kilo ===\n");    failed += run_kilo()    ? 1 : 0; }
    if (wanted("catalog")) { printf("\n=== catalog ===\n"); failed += run_catalog() ? 1 : 0; }
    if (wanted("history")) { printf("\n=== history ===\n"); failed += run_history() ? 1 : 0; }
    if (wanted("util"))    { printf("\n=== util ===\n");    failed += run_util()    ? 1 : 0; }
    if (wanted("store")) { printf("\n=== store ===\n"); failed += run_store() ? 1 : 0; }
    if (wanted("i18n"))  { printf("\n=== i18n ===\n");  failed += run_i18n()  ? 1 : 0; }
    if (wanted("speech")) { printf("\n=== speech ===\n"); failed += run_speech() ? 1 : 0; }
    if (wanted("image")) { printf("\n=== image ===\n"); failed += run_image(png, jpg) ? 1 : 0; }

    printf("\n============================================================\n");
    if (failed == 0) printf("  all suites passed\n");
    else             printf("  %d suite(s) FAILED\n", failed);
    printf("============================================================\n");
    return failed;
}
