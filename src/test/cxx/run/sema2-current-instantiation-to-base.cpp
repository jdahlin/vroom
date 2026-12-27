/* [temp.dep.expr]/2, [over.match.copy]: in a class template *this made into an
   object of a base class: a constructor template of the base may take the
   specialization, which is known at instantiation.  Boost.LEAF's
   exception::get_error_id */
template <bool, class T> struct EnableIf {};
template <class T> struct EnableIf<true, T> {
    typedef T type;
};
template <class T> struct IsCode {
    static const bool value = false;
};

struct Id {
    int value;
    int from = 0;
    Id(int v) : value(v) {}
    Id(const Id &other) : value(other.value), from(1) {}
    template <class E>
    Id(E e, typename EnableIf<IsCode<E>::value, int>::type = 0)
        : value(e.code), from(2)
    {
    }
};
template <class T> struct Exception : Id {
    int code = 9;
    Exception() : Id(5) {}
    Id returned() const { return *this; }
    int declared() const
    {
        Id copy = *this;
        Id direct(*this);
        return copy.from * 10 + direct.from;
    }
    int cast() const { return static_cast<Id>(*this).from; }
};
struct Special;
template <> struct IsCode<Exception<Special>> {
    static const bool value = true;
};

int main()
{
    Exception<int> plain;
    Id id = plain.returned();
    if (id.from != 1 || id.value != 5)
        return 1;
    if (plain.declared() != 11 || plain.cast() != 1)
        return 2;
    Exception<Special> special;
    id = special.returned();
    if (id.value != 9)
        return 3;
    if (special.declared() != 22 || special.cast() != 2)
        return 4;
    return 0;
}
