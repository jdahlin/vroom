/* pointers to members as objects ([expr.unary.op]/3, [conv.mem], [expr.mptr.oper], [expr.eq]/4,
   [expr.static.cast]/12, [abi:member-pointers]): globals, locals, members, parameters and results, null
   values, conversions between classes and the calls and accesses through them */
struct Left {
    int a;
    int first(int x) { return a + x; }
};
struct Right {
    int b;
    int c;
    int second(int x) const { return b * x; }
    int lvalue() & { return 1; }
    int constant() const & { return 2; }
    int rvalue() && { return 3; }
    int quiet() noexcept { return c; }
};
struct Both : Left, Right {
    int d;
};
struct Shape {
    int sides;
    virtual int area(int scale) { return scale; }
    virtual int corners() { return 0; }
};
struct Square : Shape {
    int area(int scale) override { return sides * scale; }
    int corners() override { return 4; }
};
struct Holder {
    int Both::*data;
    int (Both::*function)(int);
    int after = 7;
};
struct Zeroed {
    int before;
    int Both::*data;
    int (Both::*function)(int);
};

int Both::*global_data = &Both::d;
int Both::*global_null;
int Both::*global_base = &Right::c;
int (Both::*global_function)(int) = &Left::first;
int (Both::*global_adjusted)(int) const = &Right::second;
int (Shape::*global_virtual)() = &Shape::corners;
int (Both::*global_no_function)(int);
Zeroed global_zeroed;

int read(const Both &o, int Both::*p) { return o.*p; }
int call(Both *o, int (Both::*p)(int), int x) { return (o->*p)(x); }
int (Both::*choose(bool first))(int)
{
    int (Both::*none)(int) = nullptr;
    return first ? &Left::first : none;
}
template <class T, class R> R T::*member(R T::*p) { return p; }
template <class T> int dependent(T &o)
{
    int T::*p = &T::d;
    return o.*p + o.*&T::d;
}
template <class T> int dependent_call(T &o, int x)
{
    int (T::*f)(int) = &T::area;
    return (o.*f)(x);
}
static int *count(int *n)
{
    ++*n;
    return n;
}

int main()
{
    Both o;
    o.a = 1, o.b = 2, o.c = 3, o.d = 4;
    if (o.*global_data != 4 || o.*global_base != 3 || global_null || !global_base)
        return 1;
    if ((o.*global_function)(5) != 6 || (o.*global_adjusted)(5) != 10)
        return 2;
    if (global_no_function || global_zeroed.data || global_zeroed.function || global_zeroed.before)
        return 3;

    Square s;
    s.sides = 3;
    Shape *shape = &s;
    int (Shape::*area)(int) = &Shape::area;
    if (!area || (shape->*area)(2) != 6 || (shape->*global_virtual)() != 4)
        return 4;
    int (Square::*of_square)(int) = area;
    if ((s.*of_square)(3) != 9 || dependent_call(s, 4) != 12)
        return 5;

    if (read(o, &Both::d) != 4 || read(o, &Right::b) != 2 || call(&o, &Left::first, 1) != 2)
        return 6;
    if (!choose(true) || choose(false) || (o.*choose(true))(9) != 10 || choose(true) != &Left::first)
        return 7;

    /* a null pointer stays null whatever it is converted to */
    int Right::*null_data = nullptr;
    int Both::*converted = null_data;
    if (converted || converted != nullptr || static_cast<int Right::*>(converted))
        return 8;
    int (Right::*null_function)() = 0;
    int (Both::*converted_function)() = null_function;
    if (converted_function || converted_function != nullptr)
        return 9;
    /* the reverse conversion ([expr.static.cast]/12) */
    int Right::*back = static_cast<int Right::*>(global_base);
    Right &r = o;
    if (r.*back != 3 || back != &Right::c || back == &Right::b)
        return 10;
    int (Right::*back_function)(int) const = static_cast<int (Right::*)(int) const>(global_adjusted);
    if ((r.*back_function)(4) != 8 || back_function != &Right::second)
        return 11;

    if ((o.*&Right::lvalue)() != 1 || (Both().*&Right::constant)() != 2 || (Both().*&Right::rvalue)() != 3)
        return 12;
    int (Right::*loud)() = &Right::quiet;
    if ((r.*loud)() != 3 || !noexcept((r.*&Right::quiet)()) || noexcept((r.*loud)()))
        return 13;

    Holder h = {&Both::d, &Left::first};
    if (o.*h.data != 4 || (o.*h.function)(1) != 2 || h.after != 7)
        return 14;
    Holder empty = {};
    if (empty.data || empty.function)
        return 15;
    h.function = empty.function;
    h.data = member(&Both::a);
    if (h.function || h.data)
        if (o.*h.data != 1)
            return 16;
    Zeroed z = Zeroed();
    if (z.data || z.function || z.before)
        return 17;

    static int (Both::*kept)(int) = &Left::first;
    static int Both::*kept_null;
    if ((o.*kept)(2) != 3 || kept_null)
        return 18;

    o.*global_data = 40;
    (o.*global_data)++;
    (&o)->*global_data += 2;
    if (o.d != 43 || dependent(o) != 86)
        return 19;
    const Both &fixed = o;
    int Both::*const volatile chosen = o.a ? global_base : &Both::d;
    if (fixed.*chosen != 3)
        return 20;
    /* each operand evaluated once, the object first */
    int n = 0;
    Both *p = &o;
    if (p[*count(&n) - 1].*(n == 1 ? global_data : global_null) != 43 || n != 1)
        return 21;

    constexpr int Both::*fixed_member = &Right::b;
    static_assert(fixed_member != nullptr && fixed_member == &Right::b && fixed_member != &Right::c);
    if (o.*fixed_member != 2)
        return 22;
    const int Both::*wider = global_data;
    return o.*wider - 43;
}
