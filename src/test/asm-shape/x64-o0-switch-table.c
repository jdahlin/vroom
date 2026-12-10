/* -O0: a dense switch is a jump table, as clang's -O0 (its switch lowering runs at every
 * level; only bit tests wait for -O1), not a chain of compares, one per case.
 *
 * Why: SQLite's sqlite3VdbeExec dispatches each bytecode op through a switch of some 190
 * cases: at -O0 the chain made speedtest1 1.47x clang's instructions (1.006x with a table).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: dispatch: \tjmpq?\t\*%r
 * NO-TEXT: dispatch: \tcmpl\t\$5, %e
 */
int g(int);

int dispatch(int op)
{
    switch (op) {
    case 1: return g(1);
    case 2: return g(5);
    case 3: return g(7);
    case 4: return g(9);
    case 5: return g(11);
    case 6: return g(13);
    case 7: return g(2);
    case 8: return g(3);
    }
    return 0;
}
