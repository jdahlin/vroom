/* A switch whose cases are -1 and the values after zero is one jump table, from -1, as
 * clang's (LLVM sorts the cases as signed): VIR's cases are unsigned, so -1 was 0xffffffff, the
 * span past the table limit, and the lowering compared case by case.  The table now starts
 * after the widest gap between the cases, here the one across zero; the run test is
 * src/test/vcc/switch_wrapped_table.c.
 *
 * Why: nlohmann/json's lexer::scan_string, a switch on get() with case
 * char_traits<char>::eof() and a case per byte: 11x clang++'s instructions at -O0.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: _Z1fi: \tjmpq\t\*%r
 * NO-TEXT: _Z1fi: \tcmpl\t\$3,
 */
int g(int);

int f(int c)
{
    switch (c) {
    case -1: return g(9);
    case 0: return g(0);
    case 1: return g(1);
    case 2: return g(2);
    case 3: return g(3);
    case 4: return g(4);
    case 5: return g(5);
    case 6: return g(6);
    default: return 0;
    }
}
