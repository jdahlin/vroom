/* The step of a loop is in front of its header where a branch of the body skips the rest: a skipped
 * round took two jumps, over the rest and back to the top, and takes one.  Stanford/Puzzle's Fit
 * took 1.2 times clang's cycles for it, with half as many mispredicted branches again.
 *
 * The header is right behind the step, with one label and no alignment; the test behind the header
 * jumps back by itself, not over a jump back.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * MATCH: fits: \tadd[lq]\t\$\d[^:]*\n\tjg\t\S+\n\.L\w+:\n\tcmpl\t\$0[^:]*\n\tje\t
 * NO-MATCH: fits: \tcmpl\t\$0[^:]*\n\tj\w+\t\S+\n\tjmp\t
 */
extern "C" int fits(const int *piece, const int *board, int last)
{
    for (int k = 0; k <= last; k++)
        if (piece[k])
            if (board[k])
                return 0;
    return 1;
}
