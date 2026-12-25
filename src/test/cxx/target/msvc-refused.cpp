/* What Microsoft's ABI has another way of and v++ does not make yet: each
   REFUSED is one case, an error and never Linux's code (suite-cxx-target.cpp) */
#if REFUSED == 1
struct A {
    ~A();
};
void g();
void unwinds()
{
    A a;
    g();
}
#elif REFUSED == 2
void raise()
{
    throw 1;
}
#elif REFUSED == 3
int f();
thread_local int dynamic = f();
int read()
{
    return dynamic;
}
#elif REFUSED == 4
template <int *P> void f()
{
}
int a[4];
void g()
{
    f<&a[1]>();
}
#elif REFUSED == 5
void f(void (*)(int[]))
{
}
#elif REFUSED == 6
void f(int *const);
auto pointer = &f;
#elif REFUSED == 7
int f();
template <class T> struct A {
    static int value;
};
template <class T> int A<T>::value = f();
int read()
{
    return A<int>::value;
}
#elif REFUSED == 8
int f();
inline int once()
{
    static thread_local int value = f();
    return value;
}
int call()
{
    return once();
}
#elif REFUSED == 9
struct Moved {
    int x;
    Moved(const Moved &) = default;
    Moved(Moved &&);
};
void f(int, ...);
void g(Moved &m)
{
    f(1, m);
}
#elif REFUSED == 10
struct Moved {
    int x;
    constexpr Moved(int x) : x(x)
    {
    }
    Moved(const Moved &) = default;
    constexpr Moved(Moved &&m) : x(m.x)
    {
    }
};
constexpr int copied()
{
    Moved from(1), to(2);
    __builtin_memcpy(&to, &from, sizeof to);
    return to.x;
}
static_assert(copied() == 1);
#elif REFUSED == 11
struct A {
};
struct B : virtual A {
    int x;
};
int read(B *b, int B::*member)
{
    return b->*member;
}
#elif REFUSED == 12
struct A {
};
struct B : virtual A {
};
bool any(void (B::*f)())
{
    return f;
}
#elif REFUSED == 13
struct Empty {
};
struct Shares : Empty {
    [[msvc::no_unique_address]] Empty e;
};
#elif REFUSED == 14
struct A {
};
struct B : virtual A {
    int x;
};
struct Holds {
    int B::*member;
    int after;
};
#elif REFUSED == 15
struct Declared;
struct Holds {
    int Declared::*members[2];
    int after;
};
#elif REFUSED == 16
int limited(int);
int limited(int n) __attribute__((enable_if(n > 0, "")));
int both(int n)
{
    return limited(n) + limited(1);
}
#endif
