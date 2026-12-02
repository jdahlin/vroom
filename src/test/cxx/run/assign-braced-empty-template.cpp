// `x = {}` where X declares a template operator=(U &&) and an operator= from
// another type, and the implicit copy and move assignments are the others:
// the empty braces make a temporary X, assigned by the implicit move
// assignment (a non-template beats the template, [over.match.best]/2), as
// with std::optional<T> = {}.
struct Tag { explicit constexpr Tag(int) {} };
struct Value {
    int a = 1;
    int b = 2;
};
struct Slot {
    bool full = false;
    Value v;
    Slot() = default;
    Slot &operator=(Tag) { full = false; return *this; }
    template <class U = Value> Slot &operator=(U &&u) {
        full = true;
        v = static_cast<U &&>(u);
        return *this;
    }
};

int main() {
    Slot s;
    s = Value{7, 8};
    if (!s.full || s.v.a != 7)
        return 1;
    s = {};
    if (s.full || s.v.a != 1 || s.v.b != 2)
        return 2;
    return 0;
}
