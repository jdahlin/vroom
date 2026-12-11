#ifndef VCC_HOST_JUMP_H
#define VCC_HOST_JUMP_H
#define VSETJMP(buffer) setjmp(buffer)
#define VLONGJMP(buffer, value) longjmp(buffer, value)
#endif
