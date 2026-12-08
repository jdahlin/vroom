// [ext:clang_source_location]: a constructor template instantiated while
// S() = default; is defined keeps its own place, not D() = default's.
struct D {
  unsigned line = __builtin_LINE();
  D() = default;
  template <class T> constexpr D(T) {}
};
struct S {
  D d{1};
  constexpr S();
};
constexpr S::S() = default;

static_assert(S{}.d.line == __LINE__ - 8);
