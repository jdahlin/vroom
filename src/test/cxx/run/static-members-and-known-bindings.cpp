/* Static members through an ambiguous base (GCC's lookup/scoped11.C), member
   templates of structured bindings whose type a template knows
   (cpp1z/decomp56.C), the type of a static member of a template parameter
   object (cpp2a/nontype-class63a.C), a reference of an enclosing function in a
   template's local class (template/local11.C) and a dependent block-scope
   function called in a generic lambda (cpp1y/lambda-generic-local-fn1.C). */
int evaluated;

struct Base {
    static int shared;
    static int twice(int n) { return n * 2; }
    enum Kind { Chosen = 7 };
};
int Base::shared = 3;
struct Left : Base {};
struct Right : Base {};
struct Both : Left, Right {};

static Both &object(Both &b)
{
    evaluated++;
    return b;
}

static int ambiguous_base()
{
    Both b;
    Both *p = &b;
    b.Base::shared += 1;
    object(b).Base::shared += 1;
    return p->Base::shared + b.Base::twice(10) + b.Base::Chosen;
}

struct Holder {
    int value;
    template <class T> int size() const
    {
        return value + static_cast<int>(sizeof(T));
    }
};
struct Pair {
    Holder first, second;
};

template <class T> static int known_bindings()
{
    Pair pair{{10}, {20}};
    auto const &[a, b] = pair;
    Holder rows[2][1] = {{{1}}, {{2}}};
    int sum = a.size<char>() + b.template size<T>();
    for (auto &[one] : rows)
        sum += one.size<T>();
    return sum;
}

struct Constant {
    constexpr Constant(int) {}
    static int kept;
};
template <Constant N> using KeptType = decltype(N.kept);
template <int X> static int static_of_parameter_object()
{
    using Kept = KeptType<X>;
    Kept zero{};
    return zero + 5;
}

int counter;
template <class T> static int enclosing_reference()
{
    T count = counter;
    struct Local {
        static void step() { count++; }
    };
    Local::step();
    Local::step();
    return counter;
}

template <class T> static auto calls_block_function(T first)
{
    T combine(T);
    return [=](auto value) { return combine(value) + first; };
}
int combine(int value)
{
    return value + 1;
}
double combine(double value)
{
    return value * 2;
}

int main()
{
    if (ambiguous_base() != 32 || evaluated != 1)
        return 1;
    if (known_bindings<int>() != 11 + 24 + 5 + 6)
        return 2;
    if (static_of_parameter_object<3>() != 5)
        return 3;
    if (enclosing_reference<int &>() != 2)
        return 4;
    if (calls_block_function(1)(2) != 4)
        return 5;
    if (calls_block_function(1.0)(2.5) != 6.0)
        return 6;
    return 0;
}
