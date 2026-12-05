// [class.copy.elision]/3: return of a local whose conversion function to
// the (non-class) return type is a base's, not ref-qualified (libc++'s
// std::atomic<bool> through __atomic_base<bool>, clang-scan-deps): the
// implicit move changes nothing.
struct Base {
  bool v;
  operator bool() const { return v; }
};
struct Flag : Base {
  Flag(bool b) : Base{b} {}
  Flag(const Flag &) = delete;
};
int f(bool b) {
  Flag errors(b);
  return errors;
}
int main() { return f(false) + (f(true) == 1 ? 0 : 4); }
