/* diag-vxx-flags: -std=c++20 -fsema2 -Wno-unused-value */
/* [temp.dep.constexpr]: whether a scalar operand of a vector operator fits
   a lane is known at instantiation when its value is dependent.  The lines are
   clang's. */
typedef short V __attribute__((__vector_size__(8)));
typedef float F __attribute__((__vector_size__(16)));
template <int N> V a(V x) { return (x % 5) * N; }
template <int N> void t(V x) { auto r = x * N; static_assert(sizeof r == 8); static_assert(__is_same(decltype(x * N), V)); auto m = x == N; m[0]; x += N; x << N; x && N; bool b = x * N; }
template <int N> V bad(V x) { return x * (N + 100000); }
V r = bad<0>(V{});
V s = a<4>(V{});
V big = a<70000>(V{});
template <int N> void c(bool b, V x) { (void)(b ? x : x * N); F f; f * N; }
template void c<3>(bool, V); template void t<3>(V);
