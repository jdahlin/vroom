/* [class.copy.ctor]/10-11, [class.default.ctor]/2: a union with a variant
   member of a move-only class (trivial default and move constructors, a
   deleted copy) is default-constructible and trivially movable; a base with a
   user-provided copy constructor beside a trivial X(X&&) = default is moved
   by that move, not copied (libstdc++'s variant<long, move_only>, whose
   _Copy_ctor_base copy constructor would copy the alternative). */
struct Move {
    int v;
    Move() = default;
    Move(Move &&) = default;
    Move(const Move &) = delete;
};

union Storage {
    Move m;
    long x;
    Storage() : x(0) {}
};

union OnlyMove {
    Move m;
};

template <class T> struct Base {
    Storage s;
    Base() = default;
    Base(const Base &o) : t(o.t) {}
    Base(Base &&) = default;
    T t;
};

template <class T> struct Derived : Base<T> {
    using Base<T>::Base;
};

int main()
{
    OnlyMove a;
    a.m.v = 7;
    OnlyMove b(static_cast<OnlyMove &&>(a));
    Storage s;
    s.m.v = 3;
    Storage s2(static_cast<Storage &&>(s));
    Derived<Move> d;
    d.t.v = 5;
    Derived<Move> e(static_cast<Derived<Move> &&>(d));
    if (b.m.v != 7 || s2.m.v != 3 || e.t.v != 5)
        return 1;
    return 0;
}
