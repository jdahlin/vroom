/*
 * vcc's <stddef.h> (C23 7.21; C++ [support.c.headers]), from the predefined type
 * macros.
 *
 * A C library's header asks for single names: it defines __need_size_t (or
 * __need_NULL, ...) and includes this file, which then gives those names alone
 * and may be included again.  So the file as a whole has no guard, each type
 * its own.
 */
#if !defined(__need_size_t) && !defined(__need_ptrdiff_t) &&                   \
    !defined(__need_wchar_t) && !defined(__need_wint_t) &&                     \
    !defined(__need_NULL)
#define __need_size_t
#define __need_ptrdiff_t
#define __need_wchar_t
#define __need_NULL
#define __VCC_need_the_rest
#endif

#ifdef __need_size_t
#undef __need_size_t
#ifndef __VCC_SIZE_T
#define __VCC_SIZE_T
typedef __SIZE_TYPE__ size_t;
#endif
#endif

#ifdef __need_ptrdiff_t
#undef __need_ptrdiff_t
#ifndef __VCC_PTRDIFF_T
#define __VCC_PTRDIFF_T
typedef __PTRDIFF_TYPE__ ptrdiff_t;
#endif
#endif

#ifdef __need_wchar_t
#undef __need_wchar_t
/* (a keyword in C++) */
#if !defined(__cplusplus) && !defined(__VCC_WCHAR_T)
#define __VCC_WCHAR_T
typedef __WCHAR_TYPE__ wchar_t;
#endif
#endif

#ifdef __need_wint_t
#undef __need_wint_t
#ifndef __VCC_WINT_T
#define __VCC_WINT_T
typedef __WINT_TYPE__ wint_t;
#endif
#endif

#ifdef __need_NULL
#undef __need_NULL
#undef NULL
#ifndef __cplusplus
#define NULL ((void *)0)
#elif defined(_MSC_VER) || defined(__MINGW32__)
/* (as clang's: the Windows targets' NULL is the int 0, not __null) */
#define NULL 0
#else
#define NULL __null
#endif
#endif

#ifdef __VCC_need_the_rest
#undef __VCC_need_the_rest
#ifndef __VCC_STDDEF_H
#define __VCC_STDDEF_H

#define offsetof(type, member) __builtin_offsetof(type, member)

#if (defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L) ||              \
    (defined(__cplusplus) && __cplusplus >= 201103L)
#if defined(_MSC_VER) && defined(__cplusplus)
typedef double max_align_t;
#elif defined(__APPLE__) && defined(__aarch64__)
typedef long double max_align_t;
#else
/* (a type of its own, as the psABIs' users expect: overloads and mangled names
   tell it from long double) */
typedef struct {
    long long __ll __attribute__((__aligned__(__alignof__(long long))));
    long double __ld __attribute__((__aligned__(__alignof__(long double))));
} max_align_t;
#endif
#endif

#if defined(__cplusplus) && __cplusplus >= 201103L
typedef decltype(nullptr) nullptr_t;
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 202311L
#define __STDC_VERSION_STDDEF_H__ 202311L
typedef typeof(nullptr) nullptr_t;
#define unreachable() __builtin_unreachable()
#endif

#endif
#endif
