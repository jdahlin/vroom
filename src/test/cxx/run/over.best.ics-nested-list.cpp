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
}
