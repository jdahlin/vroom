/* a lambda-expression in a function template's body that is analysed while
   another template's body is instantiated (a constexpr function's
   specialization is defined where it is used): a pattern, of which each
   specialization makes its closure type */
//% flags -std=c++20
template <class P> constexpr bool apply(P &&pred) { return pred(1); }
template <class T> constexpr bool holds(const T &value)
{
    return apply([&](int v) -> bool { return v == value; });
}
template <class T> constexpr bool outer(const T &value) { return holds(value); }
int main() { return !outer(1) || outer(2L); }
