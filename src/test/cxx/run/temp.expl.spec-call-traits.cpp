/* [temp.expl.spec]: specializations declared before and after use */
extern "C" int printf(const char*,...);
template <class T> struct Ret { int k; }; template <class F, class... A> struct Call { using R = double; };
template <class F, class... A> int im(F, Ret<typename Call<F, A...>::R> r, A &&...a) { return 1; }
template <class F, class... A> int im(F, A &&...a) { return 2; }
template <class F, class... A> int in(F, Ret<double> r, A &&...a) { return 1; }
template <class F, class... A> int in(F, A &&...a) { return 2; }
template <class F, class... A> int io(F, Ret<typename Call<F>::R> r, A &&...a) { return 1; }
template <class F, class... A> int io(F, A &&...a) { return 2; }
template <class F, class... A> int ip(F, typename Call<F>::R r, A &&...a) { return 1; }
template <class F, class... A> int ip(F, A &&...a) { return 2; }
template <class T, class F, class... A> int iq(F, T r, A &&...a) { return 1; }
template <class T=int, class F, class... A> int iq(F, A &&...a) { return 2; }
int main() { Ret<double> r{}; printf("%d%d%d%d\n", im(1, Ret<double>{}, 1), in(1, Ret<double>{}), io(1, Ret<double>{}, 2), iq(1, 2, 3)); 
 printf("%d\n", ip(1, 1.0, 2)); }
