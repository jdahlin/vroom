/* cxx-run-flags: -std=c++20 */
/* [expr.call]/12, [impl.clang]: a class argument passed through an ellipsis is
   not copied in an unevaluated operand, a volatile one that no constructor
   takes too (Boost.TypeTraits' is_constructible) */
template <class T> T &&value();
struct Yes { char c; };
struct No { char c[2]; };
class Base {};
class Derived : public Base {};
template <class T> Yes binds(T);
template <class T> No binds(...);
struct Deleted { Deleted(const Deleted &) = delete; };
No any(...);
static_assert(sizeof(binds<volatile Derived &&>(value<volatile Base>())) == 2);
static_assert(sizeof(binds<volatile Base &&>(value<volatile Base>())) == 1);
static_assert(sizeof(any(value<volatile Base>())) == 2);
static_assert(sizeof(any(value<Deleted>())) == 2);
int main() { return 0; }
