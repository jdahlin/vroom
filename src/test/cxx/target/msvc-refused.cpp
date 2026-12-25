/* What Microsoft's ABI has another way of and v++ does not make yet: each
   REFUSED is one case, an error and never Linux's code (suite-cxx-target.cpp) */
#if REFUSED == 1
struct A {
    virtual int f();
};
int A::f()
{
    return 1;
}
#elif REFUSED == 2
struct A {
    virtual int f();
};
int call(A &a)
{
    return a.f();
}
#elif REFUSED == 3
struct A {
    int x;
};
struct B : virtual A {
};
void make()
{
    B b;
}
#elif REFUSED == 4
struct A {
    virtual ~A();
};
void remove(A *a)
{
    delete a;
}
#elif REFUSED == 5
struct A {
    virtual int f();
};
struct B : A {
};
B *cast(A *a)
{
    return dynamic_cast<B *>(a);
}
#elif REFUSED == 6
struct A {
    virtual int f();
};
auto member()
{
    return &A::f;
}
#elif REFUSED == 7
struct A {
    ~A();
};
void g();
void unwinds()
{
    A a;
    g();
}
#elif REFUSED == 8
void raise()
{
    throw 1;
}
#elif REFUSED == 9
int f();
thread_local int dynamic = f();
int read()
{
    return dynamic;
}
#elif REFUSED == 10
template <int *P> void f()
{
}
int a[4];
void g()
{
    f<&a[1]>();
}
#elif REFUSED == 11
void f(void (*)(int[]))
{
}
#elif REFUSED == 12
void f(int *const);
auto pointer = &f;
#elif REFUSED == 13
int f();
template <class T> struct A {
    static int value;
};
template <class T> int A<T>::value = f();
int read()
{
    return A<int>::value;
}
#elif REFUSED == 14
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
#elif REFUSED == 15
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
#elif REFUSED == 16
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
#elif REFUSED == 17
struct A {
};
struct B : virtual A {
    ~B();
};
void remove(B *b)
{
    b->~B();
}
#elif REFUSED == 18
struct A {
};
struct B : virtual A {
    int x;
};
int read(B *b, int B::*member)
{
    return b->*member;
}
#elif REFUSED == 19
struct A {
};
struct B : virtual A {
};
bool any(void (B::*f)())
{
    return f;
}
#elif REFUSED == 20
struct Empty {
};
struct Shares : Empty {
    [[msvc::no_unique_address]] Empty e;
};
#elif REFUSED == 21
struct A {
};
struct B : virtual A {
    int x;
};
struct Holds {
    int B::*member;
    int after;
};
#elif REFUSED == 22
struct Declared;
struct Holds {
    int Declared::*members[2];
    int after;
};
#endif
