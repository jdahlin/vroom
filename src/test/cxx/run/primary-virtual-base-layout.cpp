/* [abi:class-types] I: without a non-virtual dynamic base, the primary base
   is the first nearly empty virtual base that is no indirect primary base
   of another base's primary chain: C, not A (C : B, B : virtual A makes A
   one), so F is one pointer.  And [abi:class-types] II: the empty virtual
   A of G, placed after the primary chain's, does not share an address with
   the A inside B (clang: at the data size).  Repeated function specifiers
   are warnings ([impl.clang]). */
#include <stddef.h>
#include <stdio.h>

class A {
    virtual void f();
};
class B : virtual A {};
class C : B {};
class F : virtual A, virtual C {};

struct E0 {};
struct B0 : E0 {
    virtual void b();
};
class C0 : virtual E0 {
    int c;
};
struct D0 : virtual B0 {};
struct E1 : C0, virtual D0 {};
class F0 : virtual E1 {};

struct Twice {
    explicit explicit Twice(int);
    inline inline Twice();
    constexpr constexpr Twice(char);
    virtual virtual void f();
};

int main()
{
    printf("%zu %zu %zu\n", sizeof(F), sizeof(F0), sizeof(E1));
    printf("%d\n", static_cast<int>(sizeof(Twice) == sizeof(void *)));
    return 0;
}
