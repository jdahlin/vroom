/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.friend]/9 with [abi:mangle.name]: the symbols of friends defined with
   a constraint, as clang writes them.  A member-like one (a non-template with
   a trailing requires-clause, a template whose constraint names a parameter
   of a template around it) is F <unqualified-name>; one constrained by its
   own parameters alone is not.  Naming the class template by its
   injected-class-name names its parameters.  Two specializations'
   member-like friends of one signature are two functions */
template <class T> concept Any = sizeof(T) > 0;
template <class A, class B> concept Both = sizeof(A) + sizeof(B) > 0;

struct Tag {
};

template <class T> struct S : Tag {
    friend int one(Tag, S) requires Any<T>
    {
        return sizeof(T);
    }
    friend int same(Tag, T *) requires (sizeof(T) > 0)
    {
        return sizeof(T);
    }
    template <class U> friend int pick(Tag, T *, U) requires Any<T>
    {
        return sizeof(T);
    }
    template <class U> requires Any<T> friend int head(S, U)
    {
        return 1;
    }
    template <class U> requires Both<U, T> friend int both(S, U)
    {
        return 2;
    }
    template <Both<T> U> friend int constrained(S, U)
    {
        return 3;
    }
    friend int deduced(S, Both<T> auto)
    {
        return 4;
    }
    /* its own parameters' constraints alone */
    template <class U> requires Any<U> friend int own(S, U)
    {
        return 5;
    }
    template <Any U> friend int own_parameter(S, U)
    {
        return 6;
    }
    template <class U> friend int own_trailing(S, U) requires Any<U>
    {
        return 7;
    }
    friend bool operator==(S, S) requires Any<T>
    {
        return true;
    }
    template <class U> friend int operator+(S, U) requires Any<T>
    {
        return 8;
    }
    template <class U> requires (sizeof(S) > 0) friend int sized(S, U)
    {
        return 16;
    }
    template <class U> requires (sizeof(S *) > 0) friend int pointed(S, U)
    {
        return 17;
    }
    template <class U> requires Any<S> friend int concept_of(S, U)
    {
        return 18;
    }
    template <class U> friend int injected(Tag, T *, U) requires Any<S>
    {
        return sizeof(T);
    }
    friend int plain(S)
    {
        return 9;
    }
    template <class V> struct In {
        template <class U> requires Any<V> friend int inner(In, U)
        {
            return 10;
        }
        template <class U> friend int inner_own(In, U) requires Any<U>
        {
            return 11;
        }
    };
};

struct Plain {
    template <class U> friend int unchanged(Plain, U) requires Any<U>
    {
        return 12;
    }
};

namespace ns
{
template <class T> struct V {
    template <class U> requires Any<T> friend int head(V, U)
    {
        return 13;
    }
    template <class U> friend int trailing(V, U) requires Any<T>
    {
        return 14;
    }
    template <class U> requires Any<U> friend int own(V, U)
    {
        return 15;
    }
};
} // namespace ns

int main()
{
    S<int> i;
    S<double> d;
    int n = 0;
    double x = 0;
    if (one(i, i) != 4 || one(d, d) != 8)
        return 1;
    if (same(i, &n) != 4 || same(d, &x) != 8)
        return 2;
    if (pick(i, &n, 0) != 4 || pick(d, &x, 0) != 8)
        return 3;
    if (head(i, 0) != 1 || both(i, 0) != 2 || constrained(i, 0) != 3 ||
        deduced(i, 0) != 4)
        return 4;
    if (own(i, 0) != 5 || own_parameter(i, 0) != 6 || own_trailing(i, 0) != 7)
        return 5;
    if (!(i == i) || i + 0 != 8 || plain(i) != 9)
        return 6;
    S<int>::In<long> in;
    if (inner(in, 0) != 10 || inner_own(in, 0) != 11)
        return 7;
    if (unchanged(Plain{}, 0) != 12)
        return 8;
    if (sized(i, 0) != 16 || pointed(i, 0) != 17 || concept_of(i, 0) != 18)
        return 10;
    if (injected(i, &n, 0) != 4 || injected(d, &x, 0) != 8)
        return 11;
    ns::V<int> v;
    if (head(v, 0) != 13 || trailing(v, 0) != 14 || own(v, 0) != 15)
        return 9;
    return 0;
}
