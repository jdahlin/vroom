/* [temp.mem]/1, [temp.inst]/4: S<T>::C::operator= defined outside is
   instantiated when used, though S<T> has an implicit operator= of its own */
template <class T> struct D {
    class P {
        T n;

    public:
        P() : n(3) {}
        P &operator=(const P &r);
        T get() const { return n; }
        void set(T v) { n = v; }
    };
    P p;
};

template <class T>
typename D<T>::P &D<T>::P::operator=(const typename D<T>::P &r)
{
    n = r.n + 1;
    return *this;
}

int main()
{
    D<int> d;
    D<int>::P q;
    q.set(9);
    d.p = q;
    return d.p.get() - 10;
}
