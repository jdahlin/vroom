/* Windows' _setjmp(buffer) and _setjmpex(buffer) are told their caller's frame in %rdx too.
 *
 * Why: the CRT's longjmp unwinds the stack to the frame the buffer names.  The headers declare one
 * parameter and leave the second to the compiler, as cl and clang do; vcc's C left %rdx as it was, and
 * longjmp unwound to whatever that held.  A call that passes the frame itself (MinGW's header) gets nothing
 * more, nor does a function of that name defined here.
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O2
 * MATCH: plain: \t(?:movq|leaq)\t[^\n]*%rbp[^\n]*, %rdx\n(?:.*\n)*?\tcallq\t_setjmp\n
 * MATCH: with_handlers: \t(?:movq|leaq)\t[^\n]*%rbp[^\n]*, %rdx\n(?:.*\n)*?\tcallq\t_setjmpex\n
 * NO-MATCH: itself: \tmovq\t%rbp, %rdx\n
 * NO-MATCH: other: %rdx
 */
int _setjmp(void *);
int _setjmpex(void *);
int two(void *, void *) __asm__("_setjmp");
int other_setjmp(void *);
extern int buffer[64];

int plain(void) { return _setjmp(buffer); }
int with_handlers(void) { return _setjmpex(buffer); }
int itself(void *frame) { return two(buffer, frame); }
int other(void) { return other_setjmp(buffer); }
