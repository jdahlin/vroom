/* vcc's <stdarg.h> for the freestanding targets: the compiler's va_list builtins. */
#ifndef _VCC_STDARG_H
#define _VCC_STDARG_H
typedef __builtin_va_list va_list;
#define va_start(ap, ...) __builtin_va_start(ap, 0)
#define va_end(ap) __builtin_va_end(ap)
#define va_arg(ap, type) __builtin_va_arg(ap, type)
#define va_copy(dest, src) __builtin_va_copy(dest, src)
#define __va_copy(dest, src) __builtin_va_copy(dest, src)
/* glibc's <stdio.h> names it in every language mode (clang's <stdarg.h> too) */
typedef __builtin_va_list __gnuc_va_list;
#ifndef __STRICT_ANSI__
#define _VA_LIST_DEFINED
#endif
#endif
