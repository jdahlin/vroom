/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.attr.fallthrough]/1, a fallthrough statement as an if's
   substatement, followed by a statement that is not a case label (a file
   of its own: see sema2-fallthrough-nested-ill-formed.cpp) */
void in_if(int x)
{
    switch (x) {
    case 0:
        if (x)
            __attribute__((__fallthrough__));
        x++;
    case 1:
        break;
    }
}
