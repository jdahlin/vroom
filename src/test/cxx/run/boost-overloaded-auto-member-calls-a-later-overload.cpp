/* cxx-run-flags: -std=c++20 */
/* [dcl.spec.auto]/12: an auto member function calls an overload of its own name whose return type is deduced from a later body (boost cobalt op.hpp await_resume). */
struct tag {};
template <class T> struct op {
    T v;
    auto resume(int x = 0) { return resume(tag{}) + x; }
    auto resume(const tag &) { return v; }
};
int main()
{
    op<int> o{4};
    return o.resume() == 4 ? 0 : 1;
}
