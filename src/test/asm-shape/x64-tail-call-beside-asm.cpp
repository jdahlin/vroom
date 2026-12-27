/* A function with inline assembly makes tail calls (SPEC-vir.md; virbuild_tail_call_reason).
 *
 * Why: Skia's erms::memset32 fills with `rep stos` or, for a few bytes, calls the older one: the call
 * needed a frame, on the path with the assembly too, 1.7 times clang's instructions.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * MATCH: _Z4fillPjji: jmpq?\t\*
 * NO-MATCH: _Z4fillPjji: callq|%rsp
 *
 * keep, never: the assembly is given the address of a local, or may keep it; the callee may read it,
 * and the frame would be gone
 * MATCH: _Z5localPjji: callq
 * NO-MATCH: _Z5localPjji: jmp\t_Z5plainPjji
 */
extern void (*previous)(unsigned *, unsigned, int);
void plain(unsigned *, unsigned, int);
void fill(unsigned *d, unsigned v, int n)
{
    if (n < 256)
        return previous(d, v, n);
    long count = n;
    __asm__ volatile("rep stosl" : "+D"(d), "+c"(count) : "a"(v) : "memory");
}
void local(unsigned *d, unsigned v, int n)
{
    int x = n;
    __asm__ volatile("# keeps %0" : : "r"(&x) : "memory");
    plain(d, v, n);
}
