/*
 * vcc's <stdarg.h> (C23 7.16; C++ [cstdarg.syn]): the compiler's va_list builtins.
 *
 * glibc's <stdio.h> and <wchar.h> define __need___va_list to get
 * __gnuc_va_list alone: a strict C program that includes them has no va_list.
 */
#ifndef __VCC_GNUC_VA_LIST
#define __VCC_GNUC_VA_LIST
typedef __builtin_va_list __gnuc_va_list;
#endif

#ifdef __need___va_list
#undef __need___va_list
#elif !defined(__VCC_STDARG_H)
#define __VCC_STDARG_H

typedef __builtin_va_list va_list;
/* (what glibc's and mingw-w64's headers test before they declare va_list) */
#define _VA_LIST_DEFINED

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 202311L
#define __STDC_VERSION_STDARG_H__ 202311L
#endif
/* (C23: the second argument is optional and not evaluated; so in every
   edition, as programs for C23 are compiled as older C too) */
#define va_start(ap, ...) __builtin_va_start(ap, 0)
#define va_end(ap) __builtin_va_end(ap)
#define va_arg(ap, type) __builtin_va_arg(ap, type)

#define __va_copy(dest, src) __builtin_va_copy(dest, src)
#if !defined(__STRICT_ANSI__) ||                                               \
    (defined(__STDC_VERSION__) && __STDC_VERSION__ >= 199901L) ||              \
    (defined(__cplusplus) && __cplusplus >= 201103L)
#define va_copy(dest, src) __builtin_va_copy(dest, src)
#endif

#endif
