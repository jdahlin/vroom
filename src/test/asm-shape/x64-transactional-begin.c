/* _xbegin ([ext:x86_intrinsics]): the fallback address is the next
 * instruction (the .byte list: movl $-1, %eax; xbegin; movl %eax, (%rdi)), %eax is -1 on the way in and the abort's status on the way
 * back, and the transaction's store stays between it and xend.
 *
 * Why: __builtin_ia32_xbegin was unknown to code generation, and OpenMP's
 * runtime (kmp_lock.cpp) did not build.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -mrtm
 * MATCH: begun: \.byte\s+184,255,255,255,255,199,248,0,0,0,0,137,7
 * MATCH: transaction: 199,248,0,0,0,0[^$]*\$-1, [^$]*shared\(%rip\)([^$]*\$){3}[^$]*15,1,213
 */
#include <immintrin.h>
int shared;
int begun(void) { return _xbegin(); }
int transaction(int value)
{
    if (__builtin_expect(_xbegin() == _XBEGIN_STARTED, 1)) {
        shared = value;
        _xend();
        return 1;
    }
    return 0;
}
