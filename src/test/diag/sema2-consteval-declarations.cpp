/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [dcl.constexpr]/2: no allocation function is consteval; [class.virtual]/18:
   a virtual function and what it overrides are both consteval or neither; and
   a consteval function whose body has no constant result.  The lines are
   clang's. */
using size_t = decltype(sizeof 0);
struct N {
    consteval void *operator new(size_t);
    consteval void *operator new[](size_t);
    consteval void operator delete(void *);
    consteval void operator delete[](void *);
};
struct B {
    virtual consteval int f() { return 1; }
    virtual int g() { return 1; }
    virtual consteval int h() { return 1; }
};
struct D : B {
    int f();
    consteval int g() { return 2; }
    consteval int h() { return 2; }
};
template <class T> struct S {
    T v;
    S() requires (sizeof(T) == 1) {}
};
struct E {};
consteval int never() { S<E> s; return 0; }
consteval int may(bool b) { if (b) S<E> s; return 0; }
