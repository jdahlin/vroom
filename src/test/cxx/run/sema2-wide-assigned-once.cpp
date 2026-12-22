// std: c++20
/* cxx-run-flags: -fsema2 */
/* cxx-run-requires: cpu=x86_64, os!=windows */
/* An assignment to an object of a 16-byte type evaluates its right operand
   once, a call too.  Returns the number of the check that fails. */
int calls;

__int128 integer()
{
    return ++calls;
}

__float128 quad()
{
    return ++calls;
}

long double extended()
{
    return ++calls;
}

int main()
{
    __int128 i = 0;
    __float128 q = 0;
    long double l = 0;
    i = integer();
    if (calls != 1 || i != 1)
        return 1;
    q = quad();
    if (calls != 2 || q != 2)
        return 2;
    l = extended();
    if (calls != 3 || l != 3)
        return 3;
    i += integer();
    if (calls != 4 || i != 5)
        return 4;
    q *= quad();
    if (calls != 5 || q != 10)
        return 5;
    return 0;
}
