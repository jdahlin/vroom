/* [expr.sub]/1: "The expression E1 is sequenced before the expression E2",
   also where E1 is the integer and E2 the pointer: at run time, in a
   template and in a constant expression. */
int order;
int values[4] = {10, 11, 12, 13};
int index(int i)
{
    order = order * 10 + 1;
    return i;
}
int *pointer()
{
    order = order * 10 + 2;
    return values;
}
int *(*const from)() = pointer;

template <class T> int in_template(T i)
{
    order = 0;
    int read = index(i)[pointer()] + index(1)[from()];
    return read == 23 && order == 1212;
}

constexpr bool constant_order()
{
    int at = 0;
    int data[3] = {5, 6, 7};
    int read = (at = at * 10 + 1, 2)[(at = at * 10 + 2, data)];
    return read == 7 && at == 12;
}
static_assert(constant_order());

int main()
{
    if (index(3)[pointer()] != 13 || order != 12)
        return 1;
    order = 0;
    index(2)[pointer()] = 20;
    if (values[2] != 20 || order != 12)
        return 2;
    order = 0;
    if (pointer()[index(1)] != 11 || order != 21)
        return 3;
    if (!in_template(2 - 0) && values[2] != 20)
        return 4;
    values[2] = 12;
    if (!in_template(2))
        return 5;
    order = 0;
    (void)index(0)[pointer()];
    if (order != 12)
        return 6;
    /* the pointer is a sum itself */
    order = 0;
    if (index(1)[pointer() + index(1)] != 12 || order != 121)
        return 7;
    return 0;
}
