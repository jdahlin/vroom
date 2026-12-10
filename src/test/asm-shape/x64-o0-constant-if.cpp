/* -O0: an if constexpr in an instantiated template emits only the substatement its condition
 * selects ([stmt.if]/2), as clang's -O0 and as a plain if with a constant condition
 * already does: no movl $1, %eax; testl; je.
 *
 * Why: Stockfish's MultiArray::fill, `if constexpr (sizeof...(Sizes) == 0)` per element of
 * its history tables, tested at run time (bench at -O0: 1.06x -> 1.00x clang++'s
 * instructions).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * NO-TEXT: _ZN1MIJEE4fillEi: \ttestl\t
 */
template <int... S> struct M {
    short d[4];
    void fill(int v)
    {
        for (auto &e : d) {
            if constexpr (sizeof...(S) == 0)
                e = v;
            else
                e = 0;
        }
    }
};
void f(M<> &m) { m.fill(3); }

