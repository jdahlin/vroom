/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.attr.fallthrough]/1: "if the fallthrough statement is
   contained in an iteration statement, the next statement shall be part
   of the same execution of the substatement of the innermost enclosing
   iteration statement" (a file of its own: see
   sema2-fallthrough-nested-ill-formed.cpp) */
void in_loop(int x)
{
    switch (x) {
    case 0:
        while (x) {
            x--;
            [[fallthrough]];
        }
    case 1:
        break;
    }
}
