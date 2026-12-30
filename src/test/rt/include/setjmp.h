#ifndef _RT_SETJMP_H
#define _RT_SETJMP_H
#ifdef __cplusplus
extern "C" {
#endif
#ifdef _WIN32
/* Microsoft's: x64's buffer is of 16-byte elements, for movaps, and the function's
   other parameter, the frame, the compiler's */
#ifdef __aarch64__
typedef unsigned __int64 jmp_buf[24];
#else
struct __declspec(align(16)) jmp_buf_part {
    unsigned __int64 part[2];
};
typedef struct jmp_buf_part jmp_buf[16];
#endif
int _setjmp(jmp_buf);
__declspec(noreturn) void longjmp(jmp_buf, int);
#define setjmp _setjmp
#else
/* start.S's setjmp uses the first 22 words; -fexceptions programs of
   bench/cxx-run.py link glibc's instead, whose setjmp also stores the signal
   mask after them (arm64: 312 bytes), so the buffer has glibc's room. */
typedef long jmp_buf[40];
typedef long sigjmp_buf[40];
int setjmp(jmp_buf);
int _setjmp(jmp_buf);
void longjmp(jmp_buf, int) __attribute__((noreturn));
void _longjmp(jmp_buf, int) __attribute__((noreturn));
#define sigsetjmp(b, s) setjmp(b)
#define siglongjmp longjmp
#endif
#ifdef __cplusplus
}
#endif
#endif
