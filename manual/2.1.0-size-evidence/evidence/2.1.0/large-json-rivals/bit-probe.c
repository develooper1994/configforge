#include "configforge/cf_numeric.h"
#include <stdio.h>
#include <string.h>
int main(void) {
    char buf[1200];
    while (fgets(buf, sizeof buf, stdin) != NULL) {
        size_t n = strcspn(buf, "\n"), i, end = 0;
        double v = 0.0;
        int ok = cf_text_to_f64(buf, n, &v, &end);
        unsigned char bytes[sizeof v];
        memcpy(bytes, &v, sizeof bytes);
        printf("%d %lu ", ok, (unsigned long)end);
        if (ok) for (i=0;i<sizeof bytes;++i) printf("%02x", (unsigned)bytes[i]);
        puts("");
    }
    return 0;
}
