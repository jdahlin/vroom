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
struct Pair {
    int x, y;
};
template <const int *P> void f()
{
}
template <Pair Value> void g()
{
    f<&Value.y>();
}
void h()
{
    g<Pair{1, 2}>();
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
void *to_pointer(const void *__ptr32 p)
{
    return (void *)(unsigned long long)(unsigned long)p;
}
#elif REFUSED == 16
void *__ptr32 to_narrow(const void *p)
{
    return (void *__ptr32)(unsigned long)(unsigned long long)p;
}
#elif REFUSED == 17
struct Converts {
    operator int *__ptr32() const;
};
long long difference(Converts c)
{
    return c - c;
}
#endif
