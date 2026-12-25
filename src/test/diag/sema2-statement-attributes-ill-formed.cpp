/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.attr.fallthrough] misused, on clang's lines and with its
   messages */
void outside()
{
    [[fallthrough]];
}
void not_null(int a)
{
    switch (a) {
    case 4:
        [[fallthrough]] a = 2;
    case 5:
        break;
    }
}
void gnu_outside()
{
    __attribute__((fallthrough));
}
