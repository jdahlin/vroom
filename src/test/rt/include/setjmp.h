#ifndef _RT_SETJMP_H
#define _RT_SETJMP_H
#ifdef __cplusplus
extern "C" {
#endif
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
#ifdef __cplusplus
}
#endif
#endif
