/* AAPCS64 passes a class by its members' alignment: the class's own
   alignment-specifier does not start it at an even register or a 16-byte
   stack slot, a member's does (AAPCS64 B.5, C.8, C.14) */
#ifndef SHARED_H
#define SHARED_H

struct alignas(16) OnClass {
    long a, b;
};
struct OnMember {
    alignas(16) long a;
    long b;
};
struct Derived : OnClass {};
struct Holder {
    OnClass m;
};
template <int N> struct alignas(N) Templated {
    long a, b;
};

/* in registers after one int, and on the stack after seven longs and one */
#define SHAPES(X) \
    X(OnClass) X(OnMember) X(Derived) X(Holder) X(Templated<16>)

#define DECLARE(T) \
    long in_registers(int i, T s, int j); \
    long on_stack(long, long, long, long, long, long, long, long, long i, T s, \
                  long j);
SHAPES(DECLARE)

#endif
