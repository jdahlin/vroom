// [over.built]: a class converting to bool and to const char *, with an
// integer operand: + and - take the arithmetic candidate (through
// operator bool), a subscript the pointer one
/* cxx-run-flags: -std=c++98 */
static const char text[] = "abcdef";
struct Foo {
    bool b;
    operator bool() { return b; }
    operator const char *() { return text + 2; }
};
struct L {
    operator long() { return 40; }
    operator const char *() { return text; }
};

int main()
{
    Foo foo;
    foo.b = true;
    long zero = 0; // (not ptrdiff_t, which is long long here: the pointer candidate would be exact and ambiguous, as clang says)
    if (foo + zero != 1 || foo - zero != 1 || zero + foo != 1)
        return 1;
    if (zero - foo != -1)
        return 2;
    if (foo[zero] != 'c' || zero[foo] != 'c')
        return 3;
    char two = 2;
    if (foo + two != 3 || foo + 0.5 != 1.5)
        return 4;
    if (foo + foo != 2)
        return 5;
    L l;
    if (l - 1 != 39)
        return 6;
    return 0;
}
