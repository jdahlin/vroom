/* [over.match.class.deduct], [dcl.fct.default]/4: a deduction guide's trailing
   parameters with default arguments may be left out (WebKit's
   WeakPtr { *object }) */
enum class check { yes, no };
struct counter {
};
template <class T, class Impl = counter> struct weak {
    const T *object;
    check checked;
    template <class = T> weak(const T *o, check c = check::yes) : object(o), checked(c) {}
    template <class = T> weak(const T &o, check c = check::yes) : object(&o), checked(c) {}
};
template <class T, class = int> weak(const T *, check = check::yes) -> weak<T, typename T::impl>;
template <class T, class = int> weak(const T &, check = check::yes) -> weak<T, typename T::impl>;

struct node {
    using impl = long;
    int value = 5;
};
int found(weak<node, long> w) { return w.object->value + (w.checked == check::no) * 100; }

template <class T> int captured(T *o)
{
    return [w = weak{*o}] { return found(w); }();
}

template <class T> struct pair_of {
    T a, b;
};
template <class T> pair_of(T, T = T{7}) -> pair_of<T>;

int main()
{
    const node o;
    if (found(weak{&o}) != 5 || found(weak{o}) != 5 || found(weak(o)) != 5)
        return 1;
    if (found(weak(&o, check::no)) != 105 || captured(&o) != 5)
        return 2;
    pair_of p{3};
    return p.a + p.b - 3;
}
