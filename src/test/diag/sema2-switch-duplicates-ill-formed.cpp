/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [stmt.switch]/2, case values and default labels repeated: in
   clang's order (the defaults, then the values sorted in the switch
   type's order), each noting the duplicate before it */
void repeated(int x)
{
    switch (x) {
    case 1:
    case 2:
    default:
    case 1:
    case 3:
    case 2:
    default:
    case 1:
        break;
    }
}
void signed_order(int x)
{
    switch (x) {
    case 5:
    case -3:
    case 5:
    case -3:
        break;
    }
}
