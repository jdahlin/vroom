/* cxx-run-flags: -std=c++20 */
/* [expr.static.cast]/1: a static_cast to an lvalue reference type is an
   lvalue, of the temporary a converting constructor makes too ([expr.static.cast]/4;
   Boost.Asio's any_executor::prefer takes its address) */
struct A { int v; };
struct B { B(const A &a) : v(a.v + 1) {} int v; };
int read(const B *b) { return b->v; }
template <class T, class P> int f(const P &p)
{
    return read(&static_cast<const T &>(p));
}
int main() { A a{1}; return read(&static_cast<const B &>(a)) != 2 || f<B>(a) != 2; }
