#include <stdio.h>
#include <sys/stat.h>
int             __real_fsync(int fd);
static unsigned files, dirs, other;
int             __wrap_fsync(int fd) {
    struct stat st;
    if (fstat(fd, &st) != 0)
        ++other;
    else if (S_ISDIR(st.st_mode))
        ++dirs;
    else if (S_ISREG(st.st_mode))
        ++files;
    else
        ++other;
    return __real_fsync(fd);
}
__attribute__((destructor)) static void counts(void) {
    fprintf(stderr, "file=%u dir=%u other=%u\n", files, dirs, other);
}
