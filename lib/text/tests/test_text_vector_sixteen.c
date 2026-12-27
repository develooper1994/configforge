/*
 * test_text_vector_sixteen.c - test_text_vector.c, with the scans by sixteen bytes in
 * place of those by words: a processor that has AVX2 runs only the start of them in the
 * library (D-309).
 */

#define CF_TEST_SIXTEEN 1

#include "test_text_vector.c"
