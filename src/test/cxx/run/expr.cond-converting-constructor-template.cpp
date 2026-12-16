// [expr.cond]/4.3.3: an operand converts to the other's class by a constructor
// template, also where the class's other constructors are all defaulted
// (libc++'s std::variant) or it has none.

struct Source {
    int v;
};

struct Defaulted {
    int v = 0;
    Defaulted() = default;
    Defaulted(const Defaulted &) = default;
    Defaulted(Defaulted &&) = default;
    template <class A> Defaulted(const A &a) : v(a.v) {}
};

struct OnlyTemplate {
    int v;
    template <class A> OnlyTemplate(const A &a) : v(a.v) {}
};

int value(Defaulted d) { return d.v; }
int value(OnlyTemplate t) { return t.v; }

int defaulted(Source s, bool b) { return value(b ? Defaulted{} : s); }
int swapped(Source s, bool b) { return value(b ? s : Defaulted{}); }
int only(OnlyTemplate t, Source s, bool b) { return value(b ? t : s); }

int main()
{
    Source one{1}, two{2};
    if (defaulted(one, true) != 0 || defaulted(one, false) != 1)
        return 1;
    if (swapped(two, true) != 2 || swapped(two, false) != 0)
        return 2;
    if (only(OnlyTemplate(one), two, true) != 1 ||
        only(OnlyTemplate(one), two, false) != 2)
        return 3;
    return 0;
}
