/* A function template specialization whose symbol has T{} in a decltype return type: clang's
   tl <type> E. */
namespace dd {
struct Result {
  bool ok;
};
template <class L> struct E {
  template <class R> auto op(R &&r) -> decltype(r, Result{}) { return {}; }
};
} // namespace dd
int main() {
  dd::E<int> e;
  e.op(2);
  return 0;
}
