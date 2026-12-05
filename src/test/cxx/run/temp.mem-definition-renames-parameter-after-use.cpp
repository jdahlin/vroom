// [temp.local]/1: a member template of a class, used in a member function's
// body before its out-of-class definition renames its template parameter
// (clang's SymbolManager::acquire<SymExprT> defined as acquire<T>).
struct S { int v; S(int a, int b) : v(a + b) {} };
class M {
public:
  
  template <typename SymExprT, typename... Args>
  const SymExprT *acquire(Args &&...args);
  const S *make(int a) { return acquire<S>(a, 1); }
};
template <typename T, typename... Args>
const T *M::acquire(Args &&...args) {
  return new T(args...);
}
int main() { M m; return m.make(2)->v == 3 ? 0 : 1; }
