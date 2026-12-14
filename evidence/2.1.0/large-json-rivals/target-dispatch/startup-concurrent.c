#include <configforge/cf_serialize.h>
#include <pthread.h>
#include <stddef.h>

extern int cfi_toml_radix_backend(void);

static void* first_use(void* arg) {
    unsigned i;
    int* result = (int*)arg;
    for (i = 0u; i < 1024u; ++i) {
        cf_toml_prepare();
        if (cfi_toml_radix_backend() != 64) {
            *result = 1;
            break;
        }
    }
    return NULL;
}

int main(void) {
    pthread_t threads[16];
    int result[16] = {0};
    size_t i;
    for (i = 0u; i < 16u; ++i) {
        if (pthread_create(&threads[i], NULL, first_use, &result[i]) != 0) {
            return 2;
        }
    }
    for (i = 0u; i < 16u; ++i) {
        if (pthread_join(threads[i], NULL) != 0 || result[i] != 0) {
            return 3;
        }
    }
    return 0;
}
