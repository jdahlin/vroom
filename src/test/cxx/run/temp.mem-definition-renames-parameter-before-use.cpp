// [temp.local]/1: a member template whose out-of-class definition renames
// its template parameters, called after that definition (the declaration's
// parameters the first of the translation unit: index 0)
struct S { int v; S(int a, int b) : v(a + b) {} };
class M {
public:
  template <typename SymExprT, typename... Args>
  const SymExprT *acquire(Args &&...args);
};
template <typename T, typename... Args>
const T *M::acquire(Args &&...args) { return new T(args...); }
int main() { M m; return m.acquire<S>(2, 1)->v == 3 ? 0 : 1; }
