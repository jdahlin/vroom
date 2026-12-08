// [class.temporary]/4, [expr.const]/13: the temporaries of an immediate
// invocation returning std::nullptr_t are destroyed within it.
int x;
struct T {
  bool bad;
  constexpr ~T() {
    if (bad)
      ++x;
  }
};
consteval decltype(nullptr) f(const T &) { return nullptr; }
auto good = f(T{false});
auto p = f(T{true}); // expected-error {{}}
