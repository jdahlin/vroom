// [ext:clang_source_location], [expr.const]: an explicitly defaulted
// default constructor folds a default member initializer's location builtin
// at the defaulted constructor's declaration.
struct S {
  unsigned line = __builtin_LINE();
  S() = default;
};

static_assert(S{}.line == __LINE__ - 3);
