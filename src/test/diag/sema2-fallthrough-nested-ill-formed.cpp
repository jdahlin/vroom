/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.attr.fallthrough]/1, a fallthrough statement last in a
   nested block: its next statement is the one after the block (clang
   checks one function of a file that has an error: a file of its own) */
void nested(int x)
{
    switch (x) {
    case 0: {
        [[fallthrough]];
    }
        break;
    case 1:
        break;
    }
}
