// [temp.deduct.decl]/1, [temp.deduct]/8: matching an explicit specialization
// against templates constrained by enable_if_t, the one whose enable_if_t
// is false for the arguments is no match and nothing is reported (clang's
// AttrImpl.cpp equalAttrArgs<ParamIdx>).
template <bool B, class T = void> struct enable_if {};
template <class T> struct enable_if<true, T> { typedef T type; };
template <bool B, class T = void> using enable_if_t = typename enable_if<B, T>::type;
template <class T> constexpr bool is_int = false;
template <> constexpr bool is_int<int> = true;
struct Idx { int v; };
template <class T> enable_if_t<!is_int<T>, int> equal(T, T) { return 0; }
template <class T> enable_if_t<is_int<T>, int> equal(T a, T b) { return a == b; }
template <> int equal<Idx>(Idx a, Idx b) { return a.v == b.v ? 2 : 3; }
int main() { return equal(Idx{1}, Idx{1}) == 2 && equal(1, 1) == 1 ? 0 : 1; }
