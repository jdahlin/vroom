// [dcl.fct.def.default]/2: "T1 and T2 may have differing ref-qualifiers":
// X& operator=(const X&) & = default (clang's APSIntPtr).
struct P {
    const int *ptr;
    P(const int *p) : ptr(p) {}
    P(const P &) = default;
    P &operator=(const P &) & = default;
};
int main()
{
    int a = 1, b = 2;
    P x(&a), y(&b);
    x = y;
    return *x.ptr == 2 ? 0 : 1;
}
