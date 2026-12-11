// RUN: %clang_cc1 -std=c++20 -fsyntax-only -verify %s
// expected-no-diagnostics
// [expr.const]/5.19, [new.delete.array]: the replaceable nothrow form of
// new[] in a constant evaluation: its arguments are evaluated, and an
// erroneous bound ([expr.new]/8) gives the null pointer.
namespace std {
  using size_t = decltype(sizeof(0));
  struct nothrow_t { explicit nothrow_t() = default; } inline constexpr nothrow{};
}
void *operator new[](std::size_t, const std::nothrow_t &) noexcept;
constexpr bool allocated(long long n) {
  int *p = new (std::nothrow) int[n];
  bool result = p != 0;
  delete[] p;
  return result;
}
static_assert(allocated(3));
static_assert(allocated(0));
static_assert(!allocated(-1));
static_assert(!allocated(1LL << 62));
constexpr bool argument_evaluated() {
  bool ok = false;
  delete[] new ((ok = true, std::nothrow)) int[2];
  return ok;
}
static_assert(argument_evaluated());
