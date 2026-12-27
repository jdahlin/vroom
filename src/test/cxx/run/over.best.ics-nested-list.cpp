// [over.best.ics]/4: of T{{...}} the inner list is no user-defined conversion
// to T for its copy constructor, so the other constructors take it alone.
extern "C" int printf(const char *, ...);

struct Text {
    const char *s;
    int n;
    Text(const char *s, int n) : s(s), n(n) {}
};
struct Holder {
    Text text;
    int copies = 0;
    Holder(Text t) : text(t) {}
    Holder(const Holder &o) : text(o.text), copies(o.copies + 1) {}
};
struct Number {
    int value;
    int from;
    Number() : value(0), from(0) {}
    Number(int v) : value(v), from(1) {}
    Number(const Number &o) : value(o.value), from(2) {}
};
struct Derived : Number {
    Derived() : Number(7) {}
};
struct Dynamic {
    int value = 3;
    virtual int get() { return value; }
};

struct Pair {
    int sum;
    Pair(int a, int b) : sum(a + b) {}
};
struct Inheriting : Pair {
    using Pair::Pair;
};
struct Plain {
    int x;
};
struct Converted {
    int from;
    Converted(const Plain &) : from(1) {}
    Converted(const Converted &) : from(2) {}
    Converted(Converted &&) : from(3) {}
};
struct Key {
    int from;
    Key(int, int) : from(1) {}
    Key(const Key &) : from(2) {}
    Key(Plain) : from(3) {}
};

int main()
{
    Holder h{{"abc", 3}};
    printf("%s %d %d\n", h.text.s, h.text.n, h.copies);
    Number empty{{}}, one{{5}}, copied{{one}};
    printf("%d %d, %d %d, %d %d\n", empty.value, empty.from, one.value,
           one.from, copied.value, copied.from);
    Derived d;
    Number sliced{{d}};
    printf("%d %d\n", sliced.value, sliced.from);
    Dynamic a;
    a.value = 9;
    Dynamic b{{a}};
    printf("%d\n", b.get());
    Inheriting i(1, 2);
    Pair base{{i}};
    Converted c{{1}};
    Key k{{1}};
    printf("%d %d %d\n", base.sum, c.from, k.from);
}
