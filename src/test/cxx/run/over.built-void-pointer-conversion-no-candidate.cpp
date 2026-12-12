// [over.built]: a conversion to a pointer to void is no candidate of the
// built-in subscript, indirection or pointer difference; operator
// unsigned *() is used (PR7851)
/* cxx-run-flags: -std=c++98 */
static unsigned data[4];
struct X {
    operator const void *() const { return 0; }
    operator void *() { return 0; }
    operator const unsigned *() const { return data + 1; }
    operator unsigned *() { return data + 2; }
};

int main()
{
    X x;
    x[0] = 7;
    *x += 1;
    if (data[2] != 8 || x - x != 0)
        return 1;
    const X c = X();
    if (c[1] != 8)
        return 2;
    return 0;
}
