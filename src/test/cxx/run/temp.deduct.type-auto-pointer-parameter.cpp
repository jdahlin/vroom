// [temp.arg.nontype]/1, [temp.deduct.type]/13: a partial specialization of a
// template <auto*> primary whose pattern is a parameter typed R (*)(A...):
// R and A are deduced from the type of the argument.
template <auto *F> struct S;
template <typename R, typename... A, R (*F)(A...)> struct S<F> {
  static R call(A... a) { return F(a...); }
};
int f(int x) { return x + 1; }
int main() {
  if (S<&f>::call(2) == 3)
    return 0;
  return 1;
}
