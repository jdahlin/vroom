// [expr.prim.lambda.capture]/7, [temp.variadic]/5: a generic lambda with
// [&] whose body expands the enclosing function parameter pack (m(in...))
// captures each element (clang's ASTMatchersInternal.h MapAnyOfMatcherImpl).
template <class F, class... A> int call(F f, A... a) { return f(a...); }
struct M { int k; int operator()(int a, int b) const { return k * (a + b); } };
template <class... Ms> struct Impl {
  template <class... In> int operator()(In &&...in) const {
    return call([&](auto... m) { return (m(in...) + ...); }, Ms{2}...);
  }
};
int main()
{
    int a = 1;
    if (Impl<M, M>()(a, 2) != 12)
        return 1;
    return 0;
}
