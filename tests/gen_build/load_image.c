/*
 * load_image.c - an image `gen build` wrote, held to the same files read by
 * the library (tests/gen_build/build.cmake).
 *
 *     load_image configured|defaults <image> <schema> <sys-file> <user-file>
 *                [<manifest>]
 *
 * Every key of the image has the library's value, and every key the library
 * selects is in the image, but for the defaults of a `configured` one. A
 * manifest given is the one the image carries; without one it carries none.
 */
#include <configforge/cf_image.h>
#include <configforge/configforge.h>

#include <stdio.h>
#include <string.h>

static int compare(const cf_image* img, const cf_config* c, cf_bool defaults) {
    const cf_keyspace* ks    = cf_keys(c);
    size_t             want  = 0;
    int                wrong = 0;
    size_t             i;

    for (i = 0; i < cf_ks_count(ks); ++i) {
        const cf_entry* e = cf_ks_at(ks, i);
        cf_value        v;
        cf_bool         in = cf_image_get(img, e->key, e->keylen, &v);

        if (e->selected == NULL ||
            (!defaults && e->selected->source == CF_RANK_DEFAULT)) {
            if (in) {
                printf("%s is in the image\n", e->key);
                ++wrong;
            }
            continue;
        }
        ++want;
        if (!in || !cf_value_equal(&v, &e->selected->value)) {
            printf("%s: %s\n", e->key, in ? "another value" : "not in the image");
            ++wrong;
        }
    }
    if (cf_image_count(img) != want || want == 0) {
        printf("%lu keys, not %lu\n", (unsigned long)cf_image_count(img),
               (unsigned long)want);
        ++wrong;
    }
    return wrong;
}

int main(int argc, char** argv) {
    cf_error    err = CF_ERROR_INIT;
    cf_arena*   ar  = cf_arena_new(NULL, 0);
    cf_builder* b   = cf_build(NULL);
    cf_config*  c;
    cf_blob     blob;
    cf_image    img;
    int         wrong = 1;

    if (argc < 6 || argc > 7 || ar == NULL || b == NULL) {
        return 2;
    }
    (void)cf_builder_schema_file(b, argv[3]);
    cf_builder_file(b, "sys-file", CF_RANK_SYS_FILE, argv[4], NULL, 0);
    cf_builder_file(b, "user-file", CF_RANK_USER_FILE, argv[5], NULL, 0);
    c = cf_builder_create(b, &err);
    if (c != NULL && cf_blob_file(&blob, ar, argv[2], &err) &&
        cf_image_open(&img, blob.p, blob.n, &err)) {
        cf_keyspace ks;
        const char* json = NULL;
        size_t      n    = 0;

        wrong =
            compare(&img, c, (strcmp(argv[1], "defaults") == 0) ? CF_TRUE : CF_FALSE);
        if (argc == 7) {
            cf_blob file;

            if (!cf_image_manifest(&img, &json, &n) ||
                !cf_blob_file(&file, ar, argv[6], &err) || file.n != n ||
                memcmp(file.p, json, n) != 0) {
                printf("the manifest is not the image's\n");
                ++wrong;
            }
        } else if (cf_image_manifest(&img, &json, &n)) {
            printf("a manifest nobody asked for\n");
            ++wrong;
        }
        /* The image's own digest is that of what it holds. */
        if (!cf_ks_init(&ks, ar, 0) ||
            !cf_image_load(&img, &ks, CF_RANK_USER_FILE, &err)) {
            printf("load: %s\n", err.message);
            ++wrong;
        } else {
            cf_ks_resolve(&ks);
            if (cf_ks_digest(&ks) != img.digest) {
                printf("the digest is not the image's\n");
                ++wrong;
            }
        }
    } else {
        printf("%s\n", err.message);
    }
    cf_config_free(c);
    cf_arena_free(ar);
    return (wrong != 0) ? 1 : 0;
}
