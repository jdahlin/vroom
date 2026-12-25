/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.protected]/1: a protected member named by a qualified-id is reached through the object as written, not the base the qualifier converts it to: in lambda-expressions, local classes and templates */
template <class E> struct Segment {
  protected:
    E entry;
    E &at(int) { return entry; }
};
template <class E> struct External : Segment<E> {
  protected:
    using Base = Segment<E>;
};
template <class E> struct Compactible : External<E> {
    using Base = External<E>;
    int sweep();
    int inner()
    {
        auto outer = [this](int i) {
            auto innermost = [this](int j) { return Base::at(j) = j; };
            return innermost(i);
        };
        return outer(4);
    }
    int local()
    {
        struct Local {
            int reach(Compactible *c) { return c->Base::at(1) = 5; }
        };
        return Local().reach(this);
    }
};
template <class E> int Compactible<E>::sweep()
{
    const auto add = [&](int i) { return Base::at(i) = i; };
    return add(3);
}
struct Plain : External<int> {
    int data(Plain *o) { return o->External<int>::entry = 6; }
    int copied()
    {
        auto f = [*this](int i) mutable { return External<int>::at(i) = i; };
        return f(7);
    }
};
int main()
{
    Compactible<int> c;
    Plain p;
    return !(c.sweep() == 3 && c.inner() == 4 && c.local() == 5 && p.data(&p) == 6 && p.copied() == 7);
}
