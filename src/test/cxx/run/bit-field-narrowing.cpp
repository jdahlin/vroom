// [dcl.init.list]/7: a bit-field's narrower width is the source's range.
struct S {
    long long wide : 31;
    unsigned flag : 1;
    unsigned small : 15;
};
S make() { return S{5, 1, 7}; }
int main()
{
    int a{make().wide};
    bool b{make().flag};
    short c{static_cast<short>(0)};
    short d{make().small};
    return a == 5 && b && d == 7 && c == 0 ? 0 : 1;
}
