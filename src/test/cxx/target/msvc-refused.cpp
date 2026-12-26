/* What Microsoft's ABI has another way of and v++ does not make yet: each
   REFUSED is one case, an error and never Linux's code (suite-cxx-target.cpp) */
#if REFUSED == 1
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
#elif REFUSED == 2
template <int *P> void f()
{
}
int a[4];
void g()
{
    f<&a[1]>();
}
#elif REFUSED == 3
void f(void (*)(int[]))
{
}
#elif REFUSED == 4
void f(int *const);
auto pointer = &f;
#elif REFUSED == 5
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
#elif REFUSED == 6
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
#elif REFUSED == 7
struct A {
};
struct B : virtual A {
    int x;
};
int read(B *b, int B::*member)
{
    return b->*member;
}
#elif REFUSED == 8
struct A {
};
struct B : virtual A {
};
bool any(void (B::*f)())
{
    return f;
}
#elif REFUSED == 9
struct Empty {
};
struct Shares : Empty {
    [[msvc::no_unique_address]] Empty e;
};
#elif REFUSED == 10
struct A {
};
struct B : virtual A {
    int x;
};
struct Holds {
    int B::*member;
    int after;
};
#elif REFUSED == 11
struct Declared;
struct Holds {
    int Declared::*members[2];
    int after;
};
#elif REFUSED == 12
int limited(int);
int limited(int n) __attribute__((enable_if(n > 0, "")));
int both(int n)
{
    return limited(n) + limited(1);
}
#elif REFUSED == 13
int f();
int before = f();
#pragma init_seg(lib)
int constant = 3;
int early = f();
#elif REFUSED == 14
void g(char *);
void f(int n)
{
    char *space = nullptr;
    try {
        g(space);
    } catch (int) {
        space = static_cast<char *>(__builtin_alloca(n));
    }
    g(space);
}
#elif REFUSED == 15
int read(int *__ptr32 *narrow)
{
    return **narrow;
}
#elif REFUSED == 16
using U = unsigned long long;
using P = int *__ptr32;
U f(U q)
{
    return (U)(P)q;
}
#elif REFUSED == 17
using U = unsigned long long;
using P = int *__ptr32;
bool f(U a, U b)
{
    return (P)a == (P)b;
}
#elif REFUSED == 18
using U = unsigned long long;
using P = int *__ptr32;
bool f(U a, U b)
{
    return (P)a < (P)b;
}
#elif REFUSED == 19
using U = unsigned long long;
using P = int *__ptr32;
long long f(U a, U b)
{
    return (P)a - (P)b;
}
#elif REFUSED == 20
using U = unsigned long long;
using P = int *__ptr32;
void f(P *p, U q)
{
    *p = (P)q + 1;
}
#elif REFUSED == 21
using U = unsigned long long;
using P = int *__ptr32;
int f(U q)
{
    return *(P)q;
}
#elif REFUSED == 22
using U = unsigned long long;
using P = int *__ptr32;
int *f(int *q)
{
    return (int *)(P)q;
}
#elif REFUSED == 23
using P = int *__ptr32;
int x;
P q = (P)&x;
#elif REFUSED == 24
using P = int *__ptr32;
P q = (P) "ab";
#elif REFUSED == 25
using P = int *__ptr32;
int x;
P a[2] = {(P)&x, 0};
#elif REFUSED == 26
using P = int *__ptr32;
P q = (P)&q;
#elif REFUSED == 27
using P = int *__ptr32;
bool b = (P)0x100000000ull;
#elif REFUSED == 28
using P = int *__ptr32;
struct Member {
    P p = (P)5ull;
} member;
#endif
