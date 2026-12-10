/* -O0: a member function loads this from its slot once, after the parameters are stored, and
 * every member access uses that register, as clang's -O0 (this1 = load this.addr); this is a
 * prvalue that cannot change ([expr.prim.this]/2), so nothing is lost for a debugger.
 *
 * Why: Stockfish's PRNG::rand64 and StatsEntry::operator=, which reloaded this from its slot
 * for each access (bench at -O0: 1.11x clang++'s instructions).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: _ZN1P1rEv: \tmovq\t-8\(%rbp\), %rax\n\tmovq\t\(%rax\), %rcx
 * NO-TEXT: _ZN1P1rEv: \tmovq\t-8\(%rbp\), %rcx
 */
struct P {
    unsigned long s;
    unsigned long r();
};

unsigned long P::r()
{
    s ^= s >> 12;
    s ^= s << 25;
    return s * 3;
}
