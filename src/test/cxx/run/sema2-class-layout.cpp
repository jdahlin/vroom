/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [expr.sizeof], [expr.alignof] and the Itanium layout of classes
   without bases ([abi:class-types]): members at their aligned offsets in
   order, a union's at 0, the size
   rounded up to the alignment, an empty class of one byte; the type and
   expression forms, arrays of classes, references stripped */
struct A { char c; int i; };
struct B { char c; double d; char e; };
struct E {};
struct F { E e; char c; };
union U { char c; long l; short s; };
struct G { A a; U u; char tail; };
struct H { char c[3]; short s; };
struct C { A a[3]; B b; };
static_assert(sizeof(A) == 8);
static_assert(alignof(A) == 4);
static_assert(sizeof(B) == 24);
static_assert(alignof(B) == 8);
static_assert(sizeof(E) == 1);
static_assert(alignof(E) == 1);
static_assert(sizeof(F) == 2);
static_assert(sizeof(U) == 8);
static_assert(alignof(U) == 8);
static_assert(sizeof(G) == 24);
static_assert(sizeof(H) == 6);
static_assert(alignof(H) == 2);
static_assert(sizeof(C) == 48);
static_assert(sizeof(C[3]) == 144);
static_assert(alignof(C[3]) == 8);
static_assert(sizeof(A &) == 8);
static_assert(alignof(B &) == 8);
static_assert(sizeof(int *) == 8);
static_assert(alignof(long double) == 16);
static_assert(sizeof(char) == 1);
A a;
static_assert(sizeof a == 8);
static_assert(sizeof(a) == 8);
int main()
{
    return 0;
}
