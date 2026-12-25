/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.friend]/1: a friend template-id with a pack expansion among its
// arguments, whose pack has none, one or more elements
extern "C" int printf(const char *, ...);
template <class> class Function;
template <class R, class... A> Function<R(A...)> adopt(R (*)(A...));
template <class R, class... A> class Function<R(A...)> {
  public:
    R operator()(A... a) const { return f(a...); }
  private:
    enum AdoptTag { Adopt };
    Function(R (*g)(A...), AdoptTag) : f(g) {}
    friend Function adopt<R, A...>(R (*)(A...));
    R (*f)(A...);
};
template <class R, class... A> Function<R(A...)> adopt(R (*g)(A...))
{ return Function<R(A...)>(g, Function<R(A...)>::Adopt); }
int none() { return 1; }
int one(int a) { return a; }
long two(int a, char b) { return a * b; }
int main() { printf("%d %d %ld\n", adopt(none)(), adopt(one)(4), adopt(two)(3, 5)); }
