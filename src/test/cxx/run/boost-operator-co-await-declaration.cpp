/* cxx-run-flags: -std=c++20 */
/* [over.oper]/1, [expr.await]/3: operator co_await is declared, as a member
   of a class and of a class template, and mangled aw ([abi:mangling-operator];
   boost cobalt's op.hpp, thread.hpp). */
struct awaitable { int v; };
struct chan {
    int n;
    awaitable operator co_await() { return awaitable{n}; }
};
template <class T> struct tchan {
    T n;
    awaitable operator co_await() { return awaitable{n}; }
};
int main()
{
    chan c = {4};
    tchan<int> t = {5};
    return c.operator co_await().v + t.operator co_await().v == 9 ? 0 : 1;
}
