// [ext:clang_source_location], [expr.const]: __builtin_source_location()
// inside a default member initializer of an explicitly defaulted constructor
// forms the constructor's pretty function name.
namespace std {
struct source_location {
  struct __impl {
    const char *_M_file_name;
    const char *_M_function_name;
    unsigned _M_line;
    unsigned _M_column;
  };
  const __impl *impl;
  static constexpr source_location current(
      const __impl *p = __builtin_source_location()) noexcept {
    return {p};
  }
  constexpr unsigned line() const noexcept { return impl->_M_line; }
};
} // namespace std

struct S {
  std::source_location info = std::source_location::current();
  S() = default;
};

static_assert(S{}.info.line() == __LINE__ - 3);
