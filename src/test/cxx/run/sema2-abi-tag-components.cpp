/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
/* sema2: [abi:mangle.abi-tag]: the tags a name already carries are of its
   scopes' template arguments too; more than eight; the first abi_tag
   written counts, a namespace's that is not inline is none; a
   using_if_exists name nothing uses */
struct __attribute__((abi_tag("a"))) S {};
template <class T> struct W {
    struct U {};
    S f();
};
template <class T> S W<T>::f()
{
    return {};
}
W<S>::U g()
{
    return {};
}
S (W<S>::*p)() = &W<S>::f;

struct __attribute__((abi_tag("t1"))) T1 {};
struct __attribute__((abi_tag("t2"))) T2 {};
struct __attribute__((abi_tag("t3"))) T3 {};
struct __attribute__((abi_tag("t4"))) T4 {};
struct __attribute__((abi_tag("t5"))) T5 {};
struct __attribute__((abi_tag("t6"))) T6 {};
struct __attribute__((abi_tag("t7"))) T7 {};
struct __attribute__((abi_tag("t8"))) T8 {};
struct __attribute__((abi_tag("t9"))) T9 {};
T9 nine(T1, T2, T3, T4, T5, T6, T7, T8, T9)
{
    return {};
}

struct __attribute__((abi_tag("y"), abi_tag("x"))) Twice {};
Twice twice()
{
    return {};
}
namespace N __attribute__((abi_tag("n"))) {
struct In {};
}
N::In in()
{
    return {};
}

namespace Empty {}
namespace M {
using Empty::gone __attribute__((using_if_exists));
using Empty::gone __attribute__((using_if_exists));
}

int main()
{
    W<S> w;
    (w.*p)();
    g();
    twice();
    in();
    nine({}, {}, {}, {}, {}, {}, {}, {}, {});
    return 0;
}
