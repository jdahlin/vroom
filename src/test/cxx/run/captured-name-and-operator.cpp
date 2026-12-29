/* [dcl.type.decltype]/1.3, [expr.prim.lambda.closure]/12: in a
   lambda-expression's body, decltype(auto) of a variable captured by reference
   is of the variable's type, and operator() names the enclosing class's
   (GCC's decltype-auto7.C and lambda-generic-95451.C) */
// std: c++20
struct Counter {
    int base;
    int operator()()
    {
        return base;
    }
    int operator()(int by)
    {
        return base + by;
    }
    template <typename T> int from_template(T by)
    {
        return [this](auto i) { return operator()(i); }(by);
    }
    int generic()
    {
        return [this](auto) { return operator()(); }(0);
    }
};

int main()
{
    int y = 1;
    [&y] {
        decltype(auto) copy = y;
        decltype(auto) same = (y);
        copy = 10;
        same = 5;
    }();
    if (y != 5)
        return 1;
    Counter counter{3};
    if (counter.generic() != 3 || counter.from_template(4) != 7)
        return 2;
    return 0;
}
