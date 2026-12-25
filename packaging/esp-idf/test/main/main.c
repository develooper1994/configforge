/*
 * main.c - the program every package's test runs, from app_main.
 */

#define main package_main
#include "package_test.c"
#undef main

void app_main(void);

void app_main(void) {
    printf("package_test: %d\n", package_main());
}
