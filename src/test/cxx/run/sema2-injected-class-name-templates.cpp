/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.local]/1: the injected-class-name used as a template-name is its
   own class template, whatever other template of the name the namespace
   or its inline namespaces declare */
namespace N {
template <class T> struct S {
    static const int v = 1;
    template <template <class> class Q> struct R {
        static const int w = Q<int>::v;
    };
    static int f()
    {
        return R<S>::w;
    }
};
int outer()
{
    return S<int>::f();
}
inline namespace I {
template <class T> struct S {
    static const int v = 2;
    template <template <class> class Q> struct R {
        static const int w = Q<int>::v;
    };
    static int f()
    {
        return R<S>::w;
    }
};
} // namespace I
} // namespace N

namespace M {
inline namespace I {
template <class T> struct S {
    static const int v = 3;
};
} // namespace I
/* written where the primary is a member through the inline namespace only */
template <class T> struct S<T *> {
    static const int v = 4;
    template <class U> static int f()
    {
        return S<U>::v;
    }
    static int g()
    {
        return S<int>::v;
    }
};
template <class T> struct S {
    static const int v = 5;
};
} // namespace M

struct O {
    template <class T> struct S;
};
template <class T> struct S {
    static const int v = 6;
};
template <class T> struct O::S {
    static const int v = 7;
    static int f()
    {
        return S<int *>::v;
    }
};

int main()
{
    int same = N::outer() * 10 + N::I::S<int>::f();
    int partial = M::I::S<int *>::f<int>() * 10 + M::I::S<int *>::g();
    return same - 12 + (partial - 33) + (O::S<int>::f() - 7);
}
