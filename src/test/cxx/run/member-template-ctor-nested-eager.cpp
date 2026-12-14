// An out-of-class constructor template of a member class whose specialization
// is defined while the enclosing specialization is instantiated (a data
// member of its type) is defined once ([temp.inst]/2): libc++'s
// discrete_distribution::param_type.
template <class T> struct D {
    struct P {
        int v;
        P() : v(0) {}
        template <class U> P(int n, U f);
        template <class U, class V> P(U a, V b, int c);
    };
    P p_;
};

template <class T>
template <class U>
D<T>::P::P(int n, U f) : v(n + f(1))
{
}

template <class T>
template <class U, class V>
D<T>::P::P(U a, V b, int c) : v(a + b + c)
{
}

static int plus_one(int x)
{
    return x + 1;
}

int main()
{
    D<int>::P p(40, plus_one);
    D<int>::P q(1, 2L, 3);
    return p.v == 42 && q.v == 6 ? 0 : 1;
}
