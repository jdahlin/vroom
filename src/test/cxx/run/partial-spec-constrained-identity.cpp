// [temp.spec.partial.general]/3: a partial specialization whose arguments are
// the primary's parameters, more constrained than the primary
// ([temp.constr.order]).
template <class T> concept Small = sizeof(T) <= 4;
template <class T> concept Tiny = Small<T> && sizeof(T) <= 1;
template <class T> concept Big = sizeof(T) > 4;

template <Small> struct S { static int f() { return 1; } };
template <Tiny T> struct S<T> { static int f() { return 2; } };

template <class T> requires Small<T> struct U { static int f() { return 1; } };
template <class T> requires Tiny<T> struct U<T> { static int f() { return 2; } };

template <class T> struct V { static int f() { return 0; } };
template <Big T> struct V<T> { static int f() { return 3; } };

namespace N { inline namespace M {
template <class T> concept Wide = sizeof(T) >= 4;
template <class T> concept Wider = Wide<T> && sizeof(T) >= 8;
} }
template <N::Wide> struct W { static int f() { return 1; } };
template <N::Wider T> struct W<T> { static int f() { return 2; } };

int main()
{
    if (S<char>::f() != 2 || S<int>::f() != 1)
        return 1;
    if (U<char>::f() != 2 || U<int>::f() != 1)
        return 2;
    if (V<char>::f() != 0 || V<long long>::f() != 3)
        return 3;
    if (W<int>::f() != 1 || W<long long>::f() != 2)
        return 4;
    return 0;
}
