// [dcl.fct]/22, [temp.mem]/1: an abbreviated member template of a class
// template defined outside it, with the class's template-head alone
// (WebKit's Vector<T>::containsIf(const Invocable<bool(const T&)> auto &)).
// std: c++20
template <class F, class T>
concept takes = requires(const F &f, T t) { f(t); };

template <class T> struct list {
    T values[2];
    bool contains_if(const takes<T> auto &matches) const;
    int sum(auto first, auto... rest);
    template <class U> int with(U u, auto v);
};

template <class T> bool list<T>::contains_if(const takes<T> auto &matches) const
{
    return matches(values[0]) || matches(values[1]);
}
template <class E> int list<E>::sum(auto first, auto... rest)
{
    return first + (rest + ... + 0) + sizeof...(rest) * sizeof(E);
}
template <class T> template <class U> int list<T>::with(U u, auto v)
{
    return u + v + values[0];
}

int main()
{
    list<short> l = {{3, 4}};
    if (!l.contains_if([](int v) { return v == 4; }) || l.contains_if([](int v) { return v == 5; }))
        return 1;
    return l.sum(1) + l.sum(1, 2, 3) + l.with(1, 'a') - 1 - 10 - 101;
}
