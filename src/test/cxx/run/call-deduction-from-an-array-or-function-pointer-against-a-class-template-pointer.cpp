/* cxx-run-flags: -std=c++17 */
/* [temp.deduct.call]/4.3: a pointer to an array or a function is no pointer to a class derived from the template's specialization: deduction fails and the ellipsis overload is called (boost python's is_object_operators) */
template <class D> struct ops {};
struct obj : ops<obj> {};
template <class X> char helper(ops<X> const *);
struct no { char c[2]; };
no helper(...);
template <class X> X *make();
template <class L> struct is_ops { enum { value = sizeof(helper(make<L>())) == 1 }; };
static_assert(is_ops<obj>::value);
static_assert(!is_ops<int>::value);
static_assert(!is_ops<char[4]>::value);
static_assert(!is_ops<void()>::value);
int main() { return 0; }
