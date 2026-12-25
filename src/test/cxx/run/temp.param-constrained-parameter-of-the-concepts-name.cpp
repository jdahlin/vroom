/* cxx-run-flags: -std=c++20 -fsema2 */
// [basic.scope.pdecl]/12: a template parameter named as the concept that constrains it (WebCore's
// convertOptionalWithDefault)
extern "C" int printf(const char *, ...);
template <class F, class I> concept Functor = requires(F f) { static_cast<I>(f()); };
template <class I, Functor<I> Functor> I call(Functor &&f) { return f(); }
template <class T> concept Small = sizeof(T) <= 4;
template <Small Small, class U = Small> int kind(Small, U *) { return 1; }
template <class T> int kind(T, void *) { return 2; }
template <Small auto Small> int value() { return Small; }
int main() { printf("%d %d %d %d\n", call<int>([] { return 5; }), kind(1, (int *)0), kind(1.0, (void *)0), value<8>()); }
