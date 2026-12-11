/*
 * Non-local jumps that do not save the signal mask: VSETJMP and VLONGJMP are
 * POSIX's _setjmp and _longjmp, and plain setjmp and longjmp where the
 * C library has no such pair (Windows).  Macros, since setjmp must run in
 * the frame that stays alive.
 */
#ifndef VCC_PORT_JUMP_H
#define VCC_PORT_JUMP_H
#include <setjmp.h>
#include <host/jump.h>
#endif
