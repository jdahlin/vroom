// [class.copy.assign]/2, [class.member.lookup]/6: a class's implicitly-declared
// copy assignment operator hides base-class operator=; [over.match.viable]/4:
// a braced-init-list that cannot list-initialize the class does not make the
// implicit or defaulted copy assignment viable.

struct Base {
    int v;
    Base &operator=(int x) {
        v = x + 100;
        return *this;
    }
};

struct Other {
    int x;
};

struct Derived : Base {
    Derived() : Base{0} {}
    Derived(int a) : Base{a} {}
    Derived(Other o) : Base{o.x} {}
};

struct Pair {
    int a;
    int b;
};

struct Opt {
    Pair p{0, 0};
    Opt() = default;
    Opt &operator=(const Opt &) = default;
    template <class U = Pair> Opt &operator=(U &&u) {
        p = u;
        return *this;
    }
};

int main() {
    Derived d;
    Other o{7};
    d = o;
    if (d.v != 7)
        return 1;

    Opt opt;
    opt = {3, 4};
    if (opt.p.a != 3 || opt.p.b != 4)
        return 2;

    return 0;
}
