#ifndef VCC_HOST_JUMP_H
#define VCC_HOST_JUMP_H
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): setjmp must run in the caller's frame
#define VSETJMP(buffer) _setjmp(buffer)
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): the pair of VSETJMP
#define VLONGJMP(buffer, value) _longjmp(buffer, value)
#endif
