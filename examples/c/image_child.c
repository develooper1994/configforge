/* Hand an exec'd child a private image of synthetic, non-secret settings. */
#define _POSIX_C_SOURCE 200809L
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif

#include <stdio.h>

#if (defined(__unix__) || defined(__APPLE__)) && defined(CF_EXAMPLE_IMAGE_FILE)
#include <configforge/configforge.h>

#include <errno.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static void definitions(cf_builder* b) {
    cf_builder_int(b, "server.port", 8080, 1, 65535, 0);
    cf_builder_text(b, "log.level", "info", 0);
}

static int write_image(FILE* out) {
    static const cf_pair settings[] = {{"server.port", "9443"}, {"log.level", "debug"}};
    cf_error             err        = CF_ERROR_INIT;
    cf_builder*          b          = cf_build(NULL);
    cf_config*           cfg;
    char*                image;
    size_t               n;
    int                  ok;

    definitions(b);
    cf_builder_memory(b, "settings", CF_RANK_USER_FILE, settings, 2);
    cfg = cf_builder_create(b, &err);
    if (cfg == NULL) {
        return 0;
    }
    n     = cf_image_write(cf_keys(cfg), cf_sources(cfg), 0, NULL, 0);
    image = n == 0 ? NULL : (char*)malloc(n);
    ok    = image != NULL &&
            cf_image_write(cf_keys(cfg), cf_sources(cfg), 0, image, n) == n &&
            fwrite(image, 1, n, out) == n;
    free(image);
    cf_config_free(cfg);
    return ok;
}

static int read_image(const char* path) {
    cf_error    err = CF_ERROR_INIT;
    cf_source   src;
    size_t      cap   = cf_source_image_state_size();
    void*       state = malloc(cap);
    cf_builder* b;
    cf_config*  cfg;
    int         ok;

    if (state == NULL ||
        !cf_source_image_file(&src, "handoff", CF_RANK_USER_FILE, path, state, cap)) {
        free(state);
        return 0;
    }
    b = cf_build(NULL);
    definitions(b);
    cf_builder_source(b, &src);
    cfg = cf_builder_create(b, &err);
    ok  = cfg != NULL && cf_get_int(cfg, "server.port", 0) == 9443 &&
          strcmp(cf_get_text(cfg, "log.level", ""), "debug") == 0;
    cf_config_free(cfg);
    free(state);
    return ok;
}

static int run_child(int argc, char** argv, char* path) {
    int    extra        = argc == 1 ? 0 : argc - 2;
    char** cmd          = (char**)calloc((size_t)extra + 4u, sizeof *cmd);
    char   child_flag[] = "--child";
    pid_t  child;
    pid_t  waited;
    int    i;
    int    status;

    if (cmd == NULL) {
        return 0;
    }
    /* In CTest a cross emulator and its argument(s) may precede the
       executable. Native use just launches the same executable by path. */
    for (i = 0; i < extra; ++i) {
        cmd[i] = argv[i + 2];
    }
    cmd[extra]     = argv[0];
    cmd[extra + 1] = child_flag;
    cmd[extra + 2] = path;
    i = extra == 0 ? posix_spawn(&child, cmd[0], NULL, NULL, cmd, cf_environ())
                   : posix_spawnp(&child, cmd[0], NULL, NULL, cmd, cf_environ());
    free(cmd);
    if (i != 0) {
        return 0;
    }
    do {
        waited = waitpid(child, &status, 0);
    } while (waited < 0 && errno == EINTR);
    return waited == child && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

int main(int argc, char** argv) {
    char  dir[] = "/tmp/cfg-image-XXXXXX";
    char  path[sizeof dir + sizeof "/snapshot-XXXXXX"];
    int   fd;
    FILE* file;
    int   ok;

    if (argc == 3 && strcmp(argv[1], "--child") == 0) {
        return read_image(argv[2]) ? 0 : 1;
    }
    if (argc != 1 && (argc < 3 || strcmp(argv[1], "--emulator") != 0)) {
        return 1;
    }
    if (mkdtemp(dir) == NULL) {
        return 1;
    }
    sprintf(path, "%s/snapshot-XXXXXX", dir);
    fd = mkstemp(path); /* Owner-only file inside an owner-only directory. */
    if (fd < 0) {
        (void)rmdir(dir);
        return 1;
    }
    file = fdopen(fd, "wb");
    ok   = 0;
    if (file == NULL) {
        (void)close(fd);
    } else {
        ok = write_image(file);
        if (fclose(file) != 0) {
            ok = 0;
        }
    }
    if (ok) {
        ok = run_child(argc, argv, path);
    }
    if (unlink(path) != 0) {
        ok = 0;
    }
    if (rmdir(dir) != 0 || !ok) {
        return 1;
    }
    puts("child read the image");
    return 0;
}
#else
int main(void) {
    puts("skipped: requires POSIX and file-backed images");
    return 0;
}
#endif
