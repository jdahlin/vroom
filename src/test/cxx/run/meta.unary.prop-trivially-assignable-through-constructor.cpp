/* cxx-run-flags: -std=c++20 */
/* [meta.unary.prop]: __is_trivially_assignable where the assignment converts its right operand through a constructor (a construct node): non-trivial for a converting constructor of the class, trivial for an implicit copy (V8 turbolev-graph-builder.cc through libc++ is_trivially_assignable). */
struct Pod { int a; };
struct Conv { Conv() = default; Conv(int x) : v(x) {} int v = 0; };
struct Implicit { int v; Implicit() = default; };
struct FromPod { FromPod() = default; FromPod(Pod) {} int v; };
static_assert(__is_trivially_assignable(Pod &, Pod));
static_assert(__is_trivially_assignable(Pod &, const Pod &));
static_assert(!__is_trivially_assignable(Conv &, int));
static_assert(__is_trivially_assignable(Conv &, Conv));
static_assert(!__is_trivially_assignable(FromPod &, Pod));
static_assert(__is_trivially_assignable(Implicit &, Implicit &&));
int main() { return 0; }
