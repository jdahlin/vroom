/* A System V function on Windows has the Windows frame, also where __builtin_longjmp comes back.
 *
 * Why: its prologue saves registers below %rbp and aligns the locals' base below them.  The resume took the
 * base from %rbp-8, as the frame of other systems does, and then read the locals of another place.
 *
 * TARGET: x86_64-w64-mingw32
 * LEVEL: -O2
 * MATCH: destination: andq\t\$-128, %rsp\n
 * NO-MATCH: destination: leaq\t-8\(%rbp\), %r12\n
 */
void intermediate(void);
extern void *buffer[5];
__attribute__((sysv_abi)) int destination(void)
{
    volatile int late[8] __attribute__((aligned(128)));
    late[0] = 1;
    if (!__builtin_setjmp(buffer))
        intermediate();
    return late[0];
}
