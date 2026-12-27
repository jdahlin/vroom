template <class T> struct Held {
    T value;
    Held(int v) : value(v) {}
    Held(const Held &o) : value(o.value + 1) {}
};
template <class T> struct Maker {
    virtual Held<T> make(Held<T>);
    virtual int plain() { return 1; }
};
template <class T> Held<T> Maker<T>::make(Held<T> h)
{
    return Held<T>(h.value * 2);
}
template struct Maker<int>;
int through(Maker<int> &m)
{
    return m.make(Held<int>(21)).value;
}
