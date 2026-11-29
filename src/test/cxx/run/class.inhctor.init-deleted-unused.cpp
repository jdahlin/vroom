// [class.inhctor.init]/1, [class.default.ctor]/2: an inherited constructor
// that would be ill-formed to invoke is deleted, an error only where called
extern "C" int printf(const char *, ...);

struct M {
    M(int v) : value(v) {}
    int value;
};
struct N {
    N() = delete;
};
struct B {
    B(int a) : v(a) {}
    B(char, char) : v(7) {}
    int v;
};
struct NoDefault : B {
    using B::B;
    M m;
};
struct Deleted : B {
    using B::B;
    N n;
};
struct Reference : B {
    using B::B;
    int &r;
};
struct Constant : B {
    using B::B;
    const int k;
};
struct Initialized : B {
    using B::B;
    M m = M(3);
};

int main()
{
    Initialized i(4);
    int sizes = sizeof(NoDefault) + sizeof(Deleted) + sizeof(Reference) +
                sizeof(Constant);
    printf("%d %d %d\n", i.v, i.m.value, sizes);
}
