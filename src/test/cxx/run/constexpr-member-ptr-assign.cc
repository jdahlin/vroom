// [expr.const]: assigning a pointer-to-member value during constant evaluation.

struct S {
    void f() {}
    void g() {}
};

using Fn = void (S::*)();

struct Wrap {
    Fn fn;
};

constexpr Wrap make_wrap(bool b)
{
    Wrap w{&S::f};
    if (b)
        w.fn = &S::g;
    return w;
}

constexpr Wrap a = make_wrap(true);
constexpr Wrap b = make_wrap(false);

int main() { return (a.fn == &S::g && b.fn == &S::f) ? 0 : 1; }
