/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:gnu_restrict]: __restrict of a template's parameter is checked once
   the type is known: a pointer or a reference has it, another type is a
   substitution failure in a signature ([temp.deduct]/8) */
template <class T> int taken(__restrict T, int)
{
    return 1;
}
template <class T> int taken(T, long)
{
    return 2;
}

template <class T> T sum(T *a, T *b)
{
    __restrict decltype(a) p = a;
    T *__restrict q = b;
    return *p + *q;
}

int main()
{
    int x = 3, y = 4;
    if (taken<int *>(&x, 0) != 1 || taken<int &>(x, 0) != 1)
        return 1;
    if (taken<int>(x, 0) != 2)
        return 2;
    return sum(&x, &y) - 7;
}
