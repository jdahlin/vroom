//% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long or pointer): with clang it passes for wasm64 and fails its own checks for wasm32
/* cxx-run-flags: -std=c++20 */
/* cxx-run-requires: os!=windows */
// [abi:class-types], [impl.clang]: past the size of the largest empty class, only the empty subobjects of an empty base or of
// a potentially-overlapping member keep another of the same type away
struct E1 {};
struct A : virtual E1 { [[no_unique_address]] E1 m; };
struct B : virtual A {};
struct C { [[no_unique_address]] B b; };
struct D : C { E1 e; };
struct F { [[no_unique_address]] B b; E1 e; };
struct G : B { E1 e; };
struct H { B b; E1 e; };
struct I { int i; [[no_unique_address]] E1 a[3]; };
struct J : I { [[no_unique_address]] E1 e; };
struct K { int i; E1 a; };
struct M { K k; [[no_unique_address]] E1 e; };
struct N : K { [[no_unique_address]] E1 e; };
struct E2 : E1 {};
struct E3 { [[no_unique_address]] E1 x; [[no_unique_address]] E1 y; };
struct P { char c; [[no_unique_address]] E3 e3; };
struct Q : P { [[no_unique_address]] E1 e; };
struct R { E3 z[2]; [[no_unique_address]] E1 e; };
#pragma clang diagnostic ignored "-Winvalid-offsetof"
template <class T> constexpr int at = __builtin_offsetof(T, e);
static_assert(sizeof(A) == 16 && sizeof(B) == 16 && sizeof(C) == 16);
static_assert(sizeof(D) == 16 && at<D> == 8);
static_assert(sizeof(F) == 16 && at<F> == 9);
static_assert(sizeof(G) == 16 && at<G> == 8);
static_assert(sizeof(H) == 24 && at<H> == 16);
static_assert(sizeof(J) == 8 && at<J> == 0);
static_assert(sizeof(M) == 8 && at<M> == 0);
static_assert(sizeof(N) == 8 && at<N> == 0);
static_assert(sizeof(Q) == 3 && at<Q> == 2);
static_assert(sizeof(R) == 5 && at<R> == 4);
int main()
{
    D d;
    return static_cast<int>(reinterpret_cast<char *>(&d.e) - reinterpret_cast<char *>(&d)) - 8;
}
