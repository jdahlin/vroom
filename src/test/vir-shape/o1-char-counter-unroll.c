// -O1: a loop that branches and counts with a char (`for (c = 'A'; c <= 'B'; c++)`: the sum is
// extended from 8 bits each round) runs 2 rounds, a trip count that unroll-branches reads from
// the simplified loop; the loop is gone.
// Why: Dhrystone's Proc0 loop at -O1, 1.91x clang's instructions.
// ROW: unroll-branches-again
// LEVEL: -O1
// STAGE: simplify-branches
// CHECK-NOT: tally: icmp.sgt v\d+, 66
// (r += e of the first round is e)
// COUNT: tally: = add v\d+, v\d+: 1
int tally(int e, int *p)
{
    int r = 0;
    char c;

    for (c = 'A'; c <= 'B'; c++) {
        if (*p == e)
            r += e;
        r += c;
    }
    return r;
}
