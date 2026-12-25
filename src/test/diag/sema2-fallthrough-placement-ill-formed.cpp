/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.attr.fallthrough]/1: the next statement executed after a
   fallthrough statement is a case or default label of its switch, on
   clang's lines and with its messages (clang checks one function of
   a file that has an error: a file of its own) */
void followed(int a)
{
    switch (a) {
    case 2:
        [[fallthrough]];
        a = 1;
    case 3:
        break;
    }
}
