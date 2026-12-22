/* cxx-run-flags: -std=c++20 -fsema2 -fexceptions */
// [expr.cond]: the operand forms: glvalues that differ in qualification,
// bit-fields, class operands converted to each other or to a built-in
// type, void and throw operands, composite pointer types and the
// temporaries of the operand taken alone.
extern "C" int printf(const char *, ...);

struct Count {
    static int made, gone;
    int value;
    Count(int v) : value(v) { ++made; }
    Count(const Count &other) : value(other.value) { ++made; }
    ~Count() { ++gone; }
};
int Count::made;
int Count::gone;

struct Bits {
    unsigned low : 3;
    unsigned high : 5;
    unsigned whole;
};

struct Base {
    int at = 1;
};
struct Middle {
    int at = 2;
};
struct Derived : Middle, Base {
};
struct Number {
    int value;
    operator int() const { return value + 100; }
};
struct Address {
    int *p;
    operator int *() const { return p; }
};
struct FromInt {
    int value;
    FromInt(int v) : value(v) {}
};

constexpr int chosen(bool b)
{
    Bits bits{3, 17, 9};
    int low = b ? bits.low : bits.high;
    const unsigned &copy = b ? bits.high : bits.whole;
    return low * 100 + copy;
}
static_assert(chosen(true) == 317);
static_assert(chosen(false) == 1709);

/* clang has no code for an assignment to a conditional of bit-fields, but
   a constant expression evaluates it; a read through a comma reads the
   field chosen */
struct Fields {
    int a : 4;
    int b : 6;
    int n;
};
constexpr int assigned(bool c, bool d)
{
    Fields t{1, 2, 3};
    int x = 0;
    (c ? t.a : t.b) = 9;
    ++(c ? t.a : t.b);
    int y = (c ? t.a : t.b)++;
    int z = ((c ? t.a : t.n) += 20);
    int w = ((d ? (c ? t.a : t.b) : x) = 70);
    int v = (0, (c ? t.a : t.b) = 33);
    ((c ? t.a : t.b) = 5) += 3;
    return t.a + t.b * 100 + y * 10000 + z * 1000000 + w + x * 3 + v * 7 +
           t.n * 11;
}
static_assert(assigned(false, false) == 23101117 &&
              assigned(false, true) == 23100843 &&
              assigned(true, false) == -1059488 &&
              assigned(true, true) == -1059762);
Fields two = {-1, 5, 0};
int through_comma(bool c)
{
    return (0, c ? two.a : two.b);
}

int main()
{
    if (through_comma(true) != -1 || through_comma(false) != 5)
        return 99;
    volatile bool yes = true;
    volatile bool no = false;

    Bits bits{3, 17, 9};
    bits.low = 2;
    bits.whole++;
    ++bits.high;
    const unsigned &copy = yes ? bits.low : bits.high;
    bits.low = 7;
    printf("%d %d %d %d %d\n", bits.low, bits.high, bits.whole, copy,
           (int)sizeof(+(yes ? bits.low : bits.high)));

    int one = 1;
    const int two = 2;
    const int &either = no ? one : two;
    printf("%d %d\n", either, &either == &two);

    int *values = &one;
    const int *const *const outer = nullptr;
    int **inner = &values;
    const int *const *picked = yes ? inner : outer;
    printf("%d\n", **picked);

    Derived derived;
    Base base;
    Base &as_base = yes ? derived : base;
    Middle *middle = &derived;
    Derived *none = nullptr;
    printf("%d %d %d\n", as_base.at, (yes ? middle : none)->at,
           middle == (no ? middle : &derived));
    printf("%d %d\n", (no ? base : derived).at, as_base.at);

    Number number{5};
    Address address{&one};
    printf("%d %d %d\n", yes ? number : 1, yes ? 1.5 > 0 : number > 0,
           *(yes ? address : values));
    printf("%d\n", (no ? FromInt(1) : 7).value);

    int thrown = 0;
    try {
        int &kept = yes ? one : throw 1;
        kept = 11;
        int other = no ? one : throw 2;
        thrown = other;
    } catch (int e) {
        thrown = e;
    }
    printf("%d %d\n", one, thrown);

    {
        Count left(1);
        int value = (yes ? left : Count(2)).value;
        int temporary = (no ? left : Count(3)).value;
        const Count &kept = yes ? left : left;
        printf("%d %d %d\n", value, temporary, kept.value);
    }
    printf("%d %d\n", Count::made, Count::gone);
}
