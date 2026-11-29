/* A braced-init-list of one lvalue of the class as the argument of a reference
   parameter binds to it ([dcl.init.list]/3), so an rvalue reference is not
   viable and the copy assignment is chosen for a = {b}; vcc ranked the move
   assignment viable and then refused the binding. */
extern "C" int printf(const char *, ...);

struct S {
    int v = 0;
    int how = 0;
    S() = default;
    S(const S &) = default;
    S(S &&) = default;
    S &operator=(const S &o)
    {
        v = o.v;
        how = 1;
        return *this;
    }
    S &operator=(S &&o)
    {
        v = o.v;
        how = 2;
        return *this;
    }
};

static int pick(S &&)
{
    return 1;
}
static int pick(const S &)
{
    return 2;
}

int main()
{
    S a, b;
    b.v = 7;
    a = {b};
    printf("%d %d\n", a.v, a.how);
    a = {static_cast<S &&>(b)};
    printf("%d %d\n", a.v, a.how);
    a = {S()};
    printf("%d %d\n", a.v, a.how);
    printf("%d %d %d\n", pick({b}), pick({S()}), pick({static_cast<S &&>(b)}));
    return 0;
}
