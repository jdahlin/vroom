/* malloc.h for the Windows target's tests (clang's mm_malloc.h includes it there): the UCRT's aligned allocation */
#ifndef VTEST_RT_MALLOC_H
#define VTEST_RT_MALLOC_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
void *_aligned_malloc(size_t size, size_t alignment);
void _aligned_free(void *block);
#ifdef __cplusplus
}
#endif
#endif
