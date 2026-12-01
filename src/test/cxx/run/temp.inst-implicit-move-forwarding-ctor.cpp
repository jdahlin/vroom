// [temp.inst]/4: an implicitly-declared move constructor that selects a
// forwarding constructor template is not defined until it is odr-used, so
// the template's body is not instantiated unless the move is actually used.

struct Scope {
    template <class... A>
    explicit Scope(A&&... a) : v(static_cast<A&&>(a)...) {}
    Scope(const Scope&) = delete;
    int v;
};

struct Unused {
    Scope s;
};

struct Movable {
    int v;
    template <class... A>
    explicit Movable(A&&... a) : v(static_cast<A&&>(a)...) {}
    Movable(const Movable&) = delete;
    explicit operator int() const { return v; }
};

struct Used {
    Movable m;
};

int main() {
    Unused u{Scope{7}};
    Used a{Movable{35}};
    Used b{static_cast<Used&&>(a)};
    return (u.s.v + b.m.v == 42) ? 0 : 1;
}
