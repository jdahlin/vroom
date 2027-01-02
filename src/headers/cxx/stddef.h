// <stddef.h> [support.c.headers.other]: the compiler's, which has no nullptr_t.
//
// (Read again for each of the __need_ macros of libc's headers, so that it has no #pragma once.)
#include_next <stddef.h>
#ifndef _VXX_NULLPTR_T
#define _VXX_NULLPTR_T
typedef decltype(nullptr) nullptr_t;
#endif
