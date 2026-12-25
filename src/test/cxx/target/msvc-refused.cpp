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
#define FOUR(name)                                                             \
    thread_local int name##0 = f();                                            \
    thread_local int name##1 = f();                                            \
    thread_local int name##2 = f();                                            \
    thread_local int name##3 = f();
inline int many()
{
    FOUR(a) FOUR(b) FOUR(c) FOUR(d) FOUR(e) FOUR(g) FOUR(h) FOUR(i)
    thread_local int last = f();
    return a0 + last;
}
int call()
{
    return many();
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
#elif REFUSED == 8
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
#elif REFUSED == 9
struct A {
};
struct B : virtual A {
    int x;
};
int read(B *b, int B::*member)
{
    return b->*member;
}
#elif REFUSED == 10
struct A {
};
struct B : virtual A {
};
bool any(void (B::*f)())
{
    return f;
}
#elif REFUSED == 11
struct Empty {
};
struct Shares : Empty {
    [[msvc::no_unique_address]] Empty e;
};
#elif REFUSED == 12
struct A {
};
struct B : virtual A {
    int x;
};
struct Holds {
    int B::*member;
    int after;
};
#elif REFUSED == 13
struct Declared;
struct Holds {
    int Declared::*members[2];
    int after;
};
#elif REFUSED == 14
int limited(int);
int limited(int n) __attribute__((enable_if(n > 0, "")));
int both(int n)
{
    return limited(n) + limited(1);
}
#elif REFUSED == 15
int f();
int before = f();
#pragma init_seg(lib)
int constant = 3;
int early = f();
#endif
