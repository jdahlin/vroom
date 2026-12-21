/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.attr.fallthrough]/1: a fallthrough statement last in its
   switch's body has no next statement of the switch (clang checks one
   function of a file that has an error: a file of its own) */
void last(int a)
{
    switch (a) {
    case 3:
        a = 4;
        [[fallthrough]];
    }
}
