/* [temp.expl.spec]: a specialization whose return type is written from its arguments */
extern "C" int printf(const char*,...);
template <class T> struct Ret { int k; T *p; };
template <class F> struct Ctx { using C = const int; }; template <class F, class... A> struct Call { using R = double; };
struct M { template <class F, class... A> static bool im(typename Ctx<F>::C *o, F &&f, int t, Ret<typename Call<F, A...>::R> r, A &&...a) { return printf("r %d\n", (int)sizeof...(a)); }
 template <class F, class... A> static bool im(typename Ctx<F>::C *o, F &&f, int t, A &&...a) { Ret<typename Call<F, A...>::R> r{}; return im(o, static_cast<F&&>(f), t, r, static_cast<A&&>(a)...); } };
int main() { int i = 0; M::im(&i, []{}, 1); M::im(&i, []{}, 1, 2, 3); }
