/* [ext:clang_musttail] the arguments of a tail call that are on the stack go
 * where the function's own are, which Apple packs at their sizes: a byte is
 * moved as one, as what is beside it is another argument.
 *
 * TARGET: arm64-apple-macos
 * LEVEL: -O2
 * FLAGS: -std=c++20
 * MATCH: __Z6callerllllllllhhtjl: \tldrb\tw16, \[sp\]\n\tstrb\tw16, \[x29, #16\]\n
 * MATCH: __Z6callerllllllllhhtjl: \tldrb\tw16, \[sp, #1\]\n\tstrb\tw16, \[x29, #17\]\n
 * MATCH: __Z6callerllllllllhhtjl: \tldrh\tw16, \[sp, #2\]\n\tstrh\tw16, \[x29, #18\]\n
 * MATCH: __Z6callerllllllllhhtjl: \tldr\tw16, \[sp, #4\]\n\tstr\tw16, \[x29, #20\]\n
 * MATCH: __Z6callerllllllllhhtjl: \tldr\tx16, \[sp, #8\]\n\tstr\tx16, \[x29, #24\]\n
 * MATCH: __Z6callerllllllllhhtjl: \tb\t__Z6callee\w+\n
 * NO-TEXT: __Z6callerllllllllhhtjl: \tbl\t
 */
long callee(long a, long b, long c, long d, long e, long f, long g, long h,
            unsigned char i, unsigned char j, unsigned short k, unsigned l,
            long m);
long caller(long a, long b, long c, long d, long e, long f, long g, long h,
            unsigned char i, unsigned char j, unsigned short k, unsigned l,
            long m)
{
    [[clang::musttail]] return callee(b, a, c, d, e, f, g, h, j, i, k + 1,
                                      l + 1, m + 1);
}
