// [class.access.nest]/1, [class.access.base]: a nested class of C can convert
// C to its private base, and a derived class of C can convert C to its
// protected base.

struct Base {
    int x;
};

struct Outer : private Base {
    Outer(int v) : Base{v} {}
    struct Nested {
        static int get(Outer &o) {
            Base &b = o;
            return b.x;
        }
    };
};

struct Mid : protected Base {
    Mid(int v) : Base{v} {}
};

struct Sub : Mid {
    Sub(int v) : Mid(v) {}
    int get() {
        Base &b = *this;
        return b.x;
    }
};

int main() {
    Outer o(7);
    if (Outer::Nested::get(o) != 7)
        return 1;
    Sub s(9);
    if (s.get() != 9)
        return 2;
    return 0;
}
