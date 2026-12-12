/* [expr.cond]/4.1: lvalues int ** and const int *const *const: the first
   binds directly to a reference to the second's type (CWG2352), so the
   result is an lvalue of that type, designating the chosen operand
   itself. */
int one = 1, two = 2;
int *p1 = &one;
int **p = &p1;
int *p2 = &two;
const int *const *const q = &p2;
const int *const *const *address(bool c)
{
    return &(c ? p : q);
}
int main(int argc, char **)
{
    const int *const *const &ref = argc > 5 ? p : q;
    if (**ref != 2)
        return 1;
    if (address(true) != reinterpret_cast<const int *const *const *>(&p))
        return 2;
    if (address(false) != &q)
        return 3;
    if (***address(true) != 1)
        return 4;
    return 0;
}
