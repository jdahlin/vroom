// [basic.lookup.argdep], [temp.deduct.call]/1: c({"getdelim", "getline"}, n)
// whose templates only argument-dependent lookup finds (through n's class):
// the braced list deduces T of std::initializer_list<T> as const char *
// and initializes the parameter (llvm::is_contained in clang's
// UnixAPIChecker.cpp).
namespace std {
template <class T> class initializer_list {
  const T *first;
  decltype(sizeof 0) count;

public:
  initializer_list() : first(nullptr), count(0) {}
  const T *begin() const { return first; }
  const T *end() const { return first + count; }
};
} // namespace std
namespace llvm {
struct S {
  const char *p;
  S(const char *p) : p(p) {}
};
inline bool operator==(const char *a, S b) {
  while (*a && *a == *b.p)
    a++, b.p++;
  return *a == *b.p;
}
template <typename R, typename E> bool c(R &&, const E &) { return false; }
template <typename T, typename E>
bool c(std::initializer_list<T> s, const E &e) {
  for (const T &v : s)
    if (v == e)
      return true;
  return false;
}
} // namespace llvm
bool f(llvm::S n) { return c({"getdelim", "getline"}, n); }
int main() { return f("getline") && !f("open") ? 0 : 1; }
