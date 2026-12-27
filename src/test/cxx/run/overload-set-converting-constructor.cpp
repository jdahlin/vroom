/* cxx-run-flags: -std=c++20 */
// [over.over]/1, [over.ics.user]: an overload set as an argument, initializer,
// aggregate element or return value of class type: the converting constructor
// that takes a pointer to one of its functions.
struct FP { using Ptr = long (*)(int); FP(Ptr p) : m(p) {} FP(void *) : m(nullptr) {} Ptr m; };
long twice(int x) { return 2 * x; }
bool twice(char) { return true; }
template <class T> T thrice(T x) { return T(3 * x); }
long call(FP f, int x) { return f.m(x); }
long call(int *, int) { return -1; }
long byref(const FP &f, int x) { return f.m(x); }
template <class F> struct Fn;
template <class O, class... I> struct Fn<O(I...)> { constexpr Fn(O (*p)(I...)) : m(p) {} template <class U> explicit Fn(U *) = delete; O (*m)(I...); };
long callfn(const Fn<long(int)> f, int x = 4) { return f.m(x); }
struct Q { FP f; int n; };
FP give() { return twice; }
struct M { static long s(int x) { return x; } static int s(long) { return 0; } long (*k)(int); M(): k(nullptr) {} long t() { return call(s, 9) + call(&s, 1); } };
int main()
{
    if (call(twice, 4) != 8 || call(&twice, 4) != 8 || byref(twice, 5) != 10) return 1;
    if (callfn(twice) != 8) return 2;
    FP x = twice, y(twice), z{twice};
    if (x.m(1) + y.m(1) + z.m(1) != 6) return 3;
    Q q{twice, 3};
    if (q.f.m(7) != 14 || give().m(6) != 12) return 4;
    if (M().t() != 10) return 5;
    if (FP(twice).m(2) != 4) return 6;
    auto l = [](const Q &v) { return call(twice, v.n); };
    return l(q) != 6;
}
