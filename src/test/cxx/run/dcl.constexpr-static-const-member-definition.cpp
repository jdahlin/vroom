/* [dcl.constexpr]/10, [class.static.data]/4: a const static data member
   with an initializer in its class, defined outside with constexpr and no
   initializer ([ext.clang] V8's SwissNameDictionary::kGroupWidth) */
struct A {
    static const unsigned width = 16;
    static const bool wide = width == 16;
};
constexpr unsigned A::width;
constexpr bool A::wide;

static_assert(A::width == 16 && A::wide);

int read(const unsigned *p) { return static_cast<int>(*p); }

int main()
{
    if (read(&A::width) != 16)
        return 1;
    const bool *w = &A::wide;
    if (!*w)
        return 3;
    return 0;
}
