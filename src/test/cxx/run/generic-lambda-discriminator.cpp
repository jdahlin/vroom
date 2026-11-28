/* [abi:closure-types]: generic lambdas with one <lambda-sig> in one context
   numbered _, 0_, 1_ (their invented template parameters alike by
   position: Highway find_test's FindLastIf(d, in, count, always/never)) */
template <class D, class F> int call(D d, F f) { return f(d, 1); }
struct Test {
  template <class D> int operator()(D d) {
    int s = 0;
    for (int i = 0; i < 2; i++) {
      const auto greater = [i](const auto d2, const auto v) { return v > i; };
      s += call(d, greater);
    }
    const auto always = [](const auto, const auto v) { return 1; };
    const auto never = [](const auto, const auto v) { return 0; };
    return s + call(d, always) + call(d, never);
  }
};
int main() { return Test()(0) == 2 ? 0 : 1; }
