/* cxx-run-flags: -std=c++23 */
/* P2324R2: a label may end a compound-statement: a null statement follows it */
static int chosen(int k)
{
    switch (k) {
    case 1:
        return 2;
    case 2:
        k = 7;
        [[fallthrough]];
    case 3:
    default:
    }
    return k;
}
template <class T> T in_template(T k)
{
    switch (k) {
    case 1: {
        k = 5;
        break;
    }
    default:
    }
    if (k == 5)
        goto end;
    k++;
end:
    return k;
}
constexpr int constant(int k)
{
    {
        if (k)
            goto e;
        k = 5;
    e:
    }
    switch (k) {
    case 9:
    }
    return k;
}
static_assert(constant(0) == 5);
int main()
{
    return chosen(1) != 2 || chosen(2) != 7 || chosen(3) != 3 || chosen(4) != 4 || in_template(1) != 5 ||
           in_template(2) != 3 || constant(0) != 5;
}
