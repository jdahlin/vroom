/* [dcl.fct]/5: a parameter's type is adjusted alike with and without
   parentheses around its declarator, also through a typedef-name */
typedef int &R; typedef const int C; typedef int A3[3]; typedef int F(int);
template <class A, class B> struct same { static const bool v = false; };
template <class A> struct same<A, A> { static const bool v = true; };
int f1(R r); int f2(R (r)); int f3(C c); int f4(C (c)); int f5(C *p); int f6(C (*p));
int f7(A3 a); int f8(A3 (a)); int f9(F f); int f10(F (f)); int f11(const A3 a); int f12(const A3 (a));
int f13(A3 *a); int f14(A3 (*a)); int f15(volatile C *const p); int f16(volatile C (*const p));
#define S(a,b) static_assert(same<decltype(a),decltype(b)>::v)
S(f1,f2); S(f3,f4); S(f5,f6); S(f7,f8); S(f9,f10); S(f11,f12); S(f13,f14); S(f15,f16);
static_assert(same<decltype(f3), int(int)>::v); static_assert(same<decltype(f7), int(int*)>::v);
static_assert(same<decltype(f11), int(const int*)>::v); static_assert(same<decltype(f9), int(F*)>::v);
int main() {}
