/* cxx-run-flags: -std=c++20 -fsema2 */
// [over.call.func]/3: T::info() in a requirement, where info is a non-static
// member function only, is ill-formed: the requirement is not satisfied
struct CI {};
struct S { static CI *info(); };
struct D { CI &info() { return m; } CI m; };
struct Two { CI &info(); static int info(int); };
template <class T> concept HasInfo = requires { T::info(); };
static_assert(HasInfo<S>);
static_assert(!HasInfo<D>);
static_assert(!HasInfo<Two>);
template <class T> struct TC { template <class A> static bool is(A &) { return false; } };
template <HasInfo T> struct TC<T> { template <class A> static bool is(A &) { return true; } };
struct M : D { bool g(M &o) { return TC<D>::is(o); } bool h() const { return HasInfo<D>; } };
int main() { M m; return TC<D>::is(m) || !TC<S>::is(m) || m.g(m) || m.h(); }
