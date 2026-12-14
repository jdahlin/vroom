/* jump.h: setjmp and longjmp as the host compiler spells them (VSETJMP). */
#ifndef VCC_HOST_JUMP_H
#define VCC_HOST_JUMP_H
#include <setjmp.h>
#if defined(_MSC_VER) && !defined(__clang__)
#define VSETJMP(buffer) setjmp(buffer)
#else
/* The x64 CRT's _setjmp records the caller's frame, which longjmp unwinds to, from its second argument;
   MSVC's header declares one parameter and cl passes the frame itself.  Under a compiler that does not
   (clang, vcc) the argument is written here: the frame address, which makes the function keep a
   frame pointer the unwind information names. */
extern "C" int __cdecl vcc_setjmp(jmp_buf, void *)
    __attribute__((returns_twice)) __asm__("_setjmp");
#define VSETJMP(buffer) vcc_setjmp(buffer, __builtin_frame_address(0))
#endif
#define VLONGJMP(buffer, value) longjmp(buffer, value)
#endif
