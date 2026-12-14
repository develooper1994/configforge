#define _POSIX_C_SOURCE 200809L
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if (defined(__x86_64__) || defined(__i386__)) &&                                      \
    (defined(__GNUC__) || defined(__clang__))
#include <immintrin.h>
#define LAB_HAVE_AVX2 1
#else
#define LAB_HAVE_AVX2 0
#endif

typedef struct state {
    unsigned quoted, odd;
    size_t   previous;
} state;
typedef struct mask {
    uint32_t quotes, slashes, delimiters;
} masks;
typedef struct result {
    uint64_t h;
    size_t   count;
    state    st;
    size_t*  offsets;
} result;

static int structural(unsigned char c) {
    return c == '{' || c == '}' || c == '[' || c == ']' || c == ',' || c == ':';
}
static void emit(result* r, size_t i, unsigned char c) {
    r->h = (r->h ^ ((uint64_t)i * 257u + c)) * UINT64_C(1099511628211);
    if (r->offsets != NULL)
        r->offsets[r->count] = i;
    ++r->count;
}
#if LAB_HAVE_AVX2
static void event(result* r, size_t i, unsigned char c) {
    state* s = &r->st;
    if (s->odd && (s->previous == SIZE_MAX || s->previous + 1u != i))
        s->odd = 0u;
    if (c == '\\') {
        if (s->quoted)
            s->odd ^= 1u;
    } else {
        if (c == '"' && !s->odd) {
            s->quoted ^= 1u;
            emit(r, i, c);
        } else if (!s->quoted && structural(c)) {
            emit(r, i, c);
        }
        s->odd = 0u;
    }
    s->previous = i;
}

#endif

static result scalar_scan(const unsigned char* p, size_t n, size_t* offsets) {
    result r = {0u, 0u, {0u, 0u, SIZE_MAX}, offsets};
    for (size_t i = 0; i < n; ++i) {
        unsigned      prev_odd = r.st.odd;
        unsigned char c        = p[i];
        if (r.st.quoted && c == '\\') {
            r.st.odd ^= 1u;
        } else {
            r.st.odd = 0u;
            if (!prev_odd && c == '"') {
                r.st.quoted ^= 1u;
                emit(&r, i, c);
            } else if (!r.st.quoted && structural(c))
                emit(&r, i, c);
        }
    }
    return r;
}
#if LAB_HAVE_AVX2
__attribute__((target("avx2"))) static result vector_scan(const unsigned char* p,
                                                          size_t n, size_t* offsets) {
    result r = {0u, 0u, {0u, 0u, SIZE_MAX}, offsets};
    size_t i = 0u;
    for (; n - i >= 32u; i += 32u) {
        __m256i x = _mm256_loadu_si256((const __m256i_u*)(p + i));
        __m256i q = _mm256_cmpeq_epi8(x, _mm256_set1_epi8('"'));
        __m256i s = _mm256_cmpeq_epi8(x, _mm256_set1_epi8('\\'));
        __m256i a = _mm256_or_si256(_mm256_cmpeq_epi8(x, _mm256_set1_epi8('{')),
                                    _mm256_cmpeq_epi8(x, _mm256_set1_epi8('}')));
        __m256i b = _mm256_or_si256(_mm256_cmpeq_epi8(x, _mm256_set1_epi8('[')),
                                    _mm256_cmpeq_epi8(x, _mm256_set1_epi8(']')));
        __m256i c = _mm256_or_si256(_mm256_cmpeq_epi8(x, _mm256_set1_epi8(',')),
                                    _mm256_cmpeq_epi8(x, _mm256_set1_epi8(':')));
        masks   m = {
            (uint32_t)_mm256_movemask_epi8(q), (uint32_t)_mm256_movemask_epi8(s),
            (uint32_t)_mm256_movemask_epi8(_mm256_or_si256(a, _mm256_or_si256(b, c)))};
        uint32_t interesting = m.quotes | m.slashes | m.delimiters;
        while (interesting) {
            unsigned j = (unsigned)__builtin_ctz(interesting);
            event(&r, i + j, p[i + j]);
            interesting &= interesting - 1u;
        }
    }
    for (; i < n; ++i) {
        if (p[i] == '"' || p[i] == '\\' || structural(p[i]))
            event(&r, i, p[i]);
    }
    if (r.st.odd && r.st.previous != n - 1u)
        r.st.odd = 0u;
    return r;
}
#endif

static int usable_vector(void) {
#if LAB_HAVE_AVX2
    return __builtin_cpu_supports("avx2") != 0;
#else
    return 0;
#endif
}

static result chosen_scan(const unsigned char* p, size_t n, int vector,
                          size_t* offsets) {
#if LAB_HAVE_AVX2
    if (vector)
        return vector_scan(p, n, offsets);
#else
    (void)vector;
#endif
    return scalar_scan(p, n, offsets);
}

static int decimal8_scalar(const unsigned char* p, uint32_t* out) {
    uint32_t x = 0;
    for (size_t i = 0u; i < 8u; ++i) {
        unsigned v = (unsigned)p[i] - (unsigned)'0';
        if (v > 9u)
            return 0;
        x = x * 10u + v;
    }
    *out = x;
    return 1;
}

static int decimal8_swar(const unsigned char* p, uint32_t* out) {
    const uint16_t one = 1u;
    uint64_t       x;
    memcpy(&x, p, 8u);
    if (*(const unsigned char*)&one != 1u) {
        x = 0u;
        for (unsigned i = 0u; i < 8u; ++i)
            x |= (uint64_t)p[i] << (i * 8u);
    }
    if ((x & UINT64_C(0xf0f0f0f0f0f0f0f0)) != UINT64_C(0x3030303030303030) ||
        ((x + UINT64_C(0x0606060606060606)) & UINT64_C(0xf0f0f0f0f0f0f0f0)) !=
            UINT64_C(0x3030303030303030))
        return 0;
    x &= UINT64_C(0x0f0f0f0f0f0f0f0f);
    x    = (x * 10u + (x >> 8u)) & UINT64_C(0x00ff00ff00ff00ff);
    x    = (x * 100u + (x >> 16u)) & UINT64_C(0x0000ffff0000ffff);
    *out = (uint32_t)(x * 10000u + (x >> 32u));
    return 1;
}

static int matches(result a, result b) {
    return a.h == b.h && a.count == b.count && a.st.quoted == b.st.quoted &&
           a.st.odd == b.st.odd;
}

static int compare_events(const unsigned char* p, size_t n, int vector) {
    size_t scalar_offsets[528], vector_offsets[528];
    result a = scalar_scan(p, n, scalar_offsets),
           b = chosen_scan(p, n, vector, vector_offsets);
    return matches(a, b) &&
           memcmp(scalar_offsets, vector_offsets, a.count * sizeof(size_t)) == 0;
}

static uint32_t rng = UINT32_C(20261214);
static uint32_t draw(void) {
    rng ^= rng << 13u;
    rng ^= rng >> 17u;
    rng ^= rng << 5u;
    return rng;
}

static int verify(int vector, int inject) {
    static const unsigned char alphabet[] = "a{}[]:\\ \"\\\"\"    ,";
    unsigned char              p[528];
    size_t                     number_cases = 0, syntax_cases = 0;
    for (size_t i = 0; i < 50000u; ++i) {
        uint32_t a = 0, b = 0;
        for (size_t j = 0; j < 8u; ++j)
            p[j] = (unsigned char)('0' + draw() % 10u);
        if (i & 1u)
            p[draw() % 8u] = (unsigned char)(draw() & 255u);
        {
            int va = decimal8_scalar(p, &a), vb = decimal8_swar(p, &b);
            if (inject && i == 0u)
                b ^= 1u;
            if (va != vb || (va && a != b)) {
                fprintf(stderr, "decimal8 mismatch case %zu\n", i);
                return 1;
            }
        }
        ++number_cases;
    }
    for (size_t j = 0; j < 8u; ++j)
        for (unsigned b = 0; b < 256u; ++b) {
            uint32_t a = 0, u = 0;
            memcpy(p, "12345678", 8u);
            p[j]  = (unsigned char)b;
            int x = decimal8_scalar(p, &a), y = decimal8_swar(p, &u);
            if (x != y || (x && a != u))
                return 2;
            ++number_cases;
        }
    for (size_t i = 0; i < 24000u; ++i) {
        size_t n = draw() % 496u, off = draw() % 32u;
        for (size_t j = 0; j < n; ++j)
            p[off + j] = alphabet[draw() % (sizeof alphabet - 1u)];
        if (!compare_events(p + off, n, vector)) {
            fprintf(stderr, "structure mismatch case %zu, length %zu, offset %zu\n", i,
                    n, off);
            return 3;
        }
        ++syntax_cases;
    }
    for (size_t edge = 24u; edge < 72u; ++edge)
        for (size_t slashes = 0; slashes < 12u; ++slashes) {
            memset(p, 'a', sizeof p);
            p[0] = '"';
            memset(p + edge, '\\', slashes);
            p[edge + slashes]      = '"';
            p[edge + slashes + 1u] = ']';
            p[edge + slashes + 2u] = '"';
            size_t n               = edge + slashes + 3u;
            if (!matches(scalar_scan(p, n, NULL), chosen_scan(p, n, vector, NULL)))
                return 4;
            ++syntax_cases;
        }
    printf("decimal8=%zu structural=%zu backend=%s\n", number_cases, syntax_cases,
           vector ? "avx2" : "scalar");
    return 0;
}

static double tick(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t))
        exit(5);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

static int bench(const char* file, int vector) {
    FILE*          f = fopen(file, "rb");
    unsigned char* p = malloc(8u << 20u);
    size_t         n, count = 0;
    uint64_t       keep = 0;
    double         t, c;
    if (f == NULL || p == NULL)
        return 5;
    n = fread(p, 1, 8u << 20u, f);
    if (ferror(f) || n == (8u << 20u))
        return 5;
    fclose(f);
    if (!matches(scalar_scan(p, n, NULL), chosen_scan(p, n, vector, NULL)))
        return 6;
    t = tick();
    do {
        keep += chosen_scan(p, n, vector, NULL).h;
    } while (tick() - t < 0.03);
    t = tick();
    do {
        keep += chosen_scan(p, n, vector, NULL).h;
        ++count;
        c = tick() - t;
    } while (c < 0.10);
    printf("%.10f %zu %" PRIu64 "\n", c, count, keep);
    free(p);
    return 0;
}

int main(int argc, char** argv) {
    int avx = usable_vector();
    if (argc == 2 && strcmp(argv[1], "--require-avx2") == 0)
        return avx ? verify(1, 0) : 7;
    if (argc == 2 && strcmp(argv[1], "--scalar") == 0)
        return verify(0, 0);
    if (argc == 2 && strcmp(argv[1], "--self-test-failure") == 0)
        return verify(avx, 1);
    if (argc == 4 && strcmp(argv[1], "--bench") == 0) {
        int use = strcmp(argv[2], "avx2") == 0;
        return use && !avx ? 7 : bench(argv[3], use);
    }
    return verify(avx, 0);
}
