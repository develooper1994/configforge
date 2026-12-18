/* Linux link-time stubs for the two calls made by the macOS sync branch.
   This checks the application's policy, not the kernel or the disk. */
#include <errno.h>
#include <stdio.h>

#include "configforge/cf_port.h"

cf_bool cfi_file_sync(void* stream);

static int fast_error;
static int plain_error;
static int fast_calls;
static int plain_calls;

int __wrap_fcntl(int fd, int cmd, ...) {
    (void)fd;
    ++fast_calls;
    errno = cmd == F_FULLFSYNC ? fast_error : EBADF;
    return errno == 0 ? 0 : -1;
}

int __wrap_fsync(int fd) {
    (void)fd;
    ++plain_calls;
    errno = plain_error;
    return plain_error == 0 ? 0 : -1;
}

int main(void) {
    static const struct {
        int     fast_errno;
        int     plain_errno;
        int     plain_count;
        int     result_errno;
        cf_bool result;
    } cases[] = {
        {0, 0, 0, 0, CF_TRUE},          {ENOTTY, 0, 1, 0, CF_TRUE},
        {ENOTSUP, 0, 1, 0, CF_TRUE},    {EOPNOTSUPP, 0, 1, 0, CF_TRUE},
        {EINVAL, 0, 1, 0, CF_TRUE},     {ENOTSUP, EIO, 1, EIO, CF_FALSE},
        {EIO, 0, 0, EIO, CF_FALSE},     {ENOSPC, 0, 0, ENOSPC, CF_FALSE},
        {EBADF, 0, 0, EBADF, CF_FALSE}, {EINTR, 0, 0, EINTR, CF_FALSE},
    };
    size_t i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        fast_error  = cases[i].fast_errno;
        plain_error = cases[i].plain_errno;
        fast_calls  = 0;
        plain_calls = 0;
        if (cfi_file_sync(stdout) != cases[i].result ||
            (cases[i].result_errno != 0 && errno != cases[i].result_errno) ||
            fast_calls != 1 || plain_calls != cases[i].plain_count) {
            fprintf(stderr, "sync policy case %zu failed\n", i);
            return 1;
        }
    }
    puts("10 full-sync policy cases passed");
    return 0;
}
