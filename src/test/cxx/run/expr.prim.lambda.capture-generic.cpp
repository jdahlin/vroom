/* cxx-run-flags: -std=c++20 -fsema2 */
/*
 * [expr.prim.lambda.capture]/7: what a generic lambda-expression captures of
 * the constants and of the object that its body names in expressions that
 * depend on its parameters, or on the templates' around it.
 */
extern "C" int printf(const char *, ...);

/* the second takes its argument by reference: an odr-use */
static int pick(int value, double)
{
    return value;
}
static int pick(const int &object, int)
{
    return object + 1;
}

/* captured, the instantiation decides nothing: the size says so */
static void constant()
{
    const int x = 10;
    auto by_size = [=](auto a) { return pick(x, a); };
    auto unused = [=](auto a) { return (void)a, x; };
    printf("%d %d %d\n", by_size(1), by_size(1.0), unused(1));
    printf("%d %d\n", (int)sizeof by_size, (int)sizeof unused);
}

/* each instantiation of a lambda-expression in a template, or in another
   generic one, captures through those around it */
template <class T> static int nested(T t)
{
    const int x = 20;
    auto outer = [=](auto a) {
        const int y = 3;
        return [=](char b) {
            return [=](auto c) { return pick(x, c) * 100 + pick(y, a) + b; };
        };
    };
    return outer(t)('\1')(1) + outer(t)('\2')(2.0);
}

/* none of the lambda-expressions around can, and this one need not */
template <class T> static int no_default(T t)
{
    const int x = 30;
    auto outer = [](auto a) {
        return [=](auto b) { return pick(x, b) + (int)a; };
    };
    return outer(t)(1.0);
}

/* a reference to an object of static storage duration is no odr-use */
template <class T> static auto referent(T t)
{
    static T kept;
    kept = t;
    T &reference = kept;
    return [](auto a) { return reference += (T)a; };
}

struct Unrelated {
    static int bar(double)
    {
        return 1;
    }
    int bar(int)
    {
        return 2;
    }
};

struct Object {
    int member = 5;
    int f(int a)
    {
        return member + a;
    }
    static int f(double)
    {
        return -1;
    }

    /* `this`, as the arguments of the templates around choose */
    template <class T> int chosen(T t)
    {
        auto lambda = [=, this](auto a) { return f(T{}) * 10 + f(a); };
        auto within = [=, this](auto a) {
            return [=, this](int i) {
                return [=, this](auto b) { return f(decltype(a){}) + f(b) + i; };
            };
        };
        return lambda(t) + within(t)(1)(2.0) + within(1.0)(1)(2);
    }

    /* called where `this` is no Unrelated: the static one */
    template <class T> int other()
    {
        auto lambda = [](auto a) { return T::bar(a); };
        return lambda(1) + lambda(1.0);
    }
};

/* a default member initializer's */
struct Called {
    int value;
    template <class F> Called(F f) : value(f(3) + f(1.0))
    {
    }
};
template <class T> struct Initialized {
    int member = 7;
    int f(int a)
    {
        return member * a;
    }
    static int f(double)
    {
        return 1;
    }
    T called = [=, this](auto a) { return f(a); };
};

int main()
{
    constant();
    printf("%d %d\n", nested(1), nested(1.5));
    printf("%d\n", no_default(4));
    auto first = referent(1);
    first(2);
    auto second = referent(2.5);
    second(1);
    printf("%d %d\n", first(4), (int)(second(1) * 2));
    Object object;
    printf("%d %d\n", object.chosen(1), object.chosen(1.0));
    printf("%d\n", object.other<Unrelated>());
    printf("%d\n", Initialized<Called>().called.value);
    return 0;
}
