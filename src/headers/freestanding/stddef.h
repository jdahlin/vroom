/* vcc's <stddef.h> for the freestanding targets, from the predefined type macros. */
#ifndef _VCC_STDDEF_H
#define _VCC_STDDEF_H
typedef __SIZE_TYPE__ size_t;
typedef __PTRDIFF_TYPE__ ptrdiff_t;
#ifndef __cplusplus
typedef __WCHAR_TYPE__ wchar_t;
#endif
#ifndef NULL
#ifdef __cplusplus
#if defined(_MSC_VER) ||                                                       \
    defined(                                                                   \
        __MINGW32__) /* (as clang's: the Windows targets' NULL is the int 0, not __null) */
#define NULL 0
#else
#define NULL __null
#endif
#else
#define NULL ((void *)0)
#endif
#endif
#define offsetof(type, member) __builtin_offsetof(type, member)
#if defined(__APPLE__) && defined(__aarch64__) &&                              \
    ((defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L) ||             \
     (defined(__cplusplus) && __cplusplus >= 201103L))
typedef long double max_align_t;
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
typedef struct {
    long long __ll __attribute__((__aligned__(__alignof__(long long))));
    long double __ld __attribute__((__aligned__(__alignof__(long double))));
} max_align_t;
#endif
#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 202311L
typedef typeof(nullptr) nullptr_t;
#define unreachable() __builtin_unreachable()
#endif
#endif
