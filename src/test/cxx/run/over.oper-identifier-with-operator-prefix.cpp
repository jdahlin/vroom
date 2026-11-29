// [over.oper]/6 applies to operator-function-ids only: a function template
// named operator_new_impl is an ordinary identifier, called with no
// class or enumeration argument.
template <int N> int operator_new_impl(int x) { return x + N; }
int main() {
  if (operator_new_impl<2>(1) == 3)
    return 0;
  return 1;
}
