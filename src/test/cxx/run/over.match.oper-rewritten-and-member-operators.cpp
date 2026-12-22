/* [over.match.oper]/3.4, /8, /9: rewritten comparisons and those of
   reversed operands; [over.call], [over.sub], [over.ref]: operators of an
   object; [class.copy.assign]/2: the implicit assignment operator beside
   declared ones. */
extern "C" int printf(const char *, ...);

/* a comparison category of our own */
struct Order {
    int sign;
    friend bool operator<(Order o, int) { return o.sign < 0; }
    friend bool operator>(Order o, int) { return o.sign > 0; }
    friend bool operator<=(Order o, int) { return o.sign <= 0; }
    friend bool operator<(int, Order o) { return 0 < o.sign; }
    friend bool operator>(int, Order o) { return 0 > o.sign; }
};

struct Number {
    int value;
    bool operator==(const Number &other) const
    {
        printf("== ");
        return value == other.value;
    }
    Order operator<=>(int other) const
    {
        printf("<=> ");
        return Order{value - other};
    }
    bool operator==(int other) const { return value == other; }
};

/* an operator!= beside operator== leaves no reversed candidate */
struct Left {
    int n;
};
struct Right {
    int n;
};
bool operator==(const Left &a, const Right &b) { return a.n == b.n; }
int operator!=(const Left &a, const Right &b) { return 10 * (a.n != b.n); }

template <class T> struct Box {
    T held;
    template <class U> bool operator==(const Box<U> &other) const
    {
        return held == other.held;
    }
    T &operator[](int) { return held; }
    const T &operator[](long) const { return held; }
    T *operator->() { return &held; }
    int operator()(int a, int b = 5) const { return held.value + a + b; }
    template <class U> int operator()(U *p) const { return *p; }
};
struct Outer {
    Box<Number> inner;
    Box<Number> &operator->() { return inner; }
};

struct Ptr {
    unsigned long bits;
};
struct Tagged : Ptr {
    int tag = 0;
    Tagged &operator=(Ptr other)
    {
        bits = other.bits;
        tag = 100;
        return *this;
    }
};
struct Smaller : Tagged {
};

template <class F> int apply(F f, int a) { return f(a) + f(a, 1); }
template <class T> bool different(const T &a, const T &b) { return a != b; }

int main()
{
    Number a{1};
    Number b{2};
    printf("%d %d\n", a == b, a != b);
    printf("%d %d %d\n", a == 1, 1 == a, 2 != a);
    printf("%d %d %d %d\n", a < 3, a > 3, 3 > b, 0 < b);
    printf("%d\n", Left{1} != Right{2});
    printf("%d\n", Left{1} == Right{1});
    Box<Number> box{{4}};
    Box<Number> same{{4}};
    printf("%d %d\n", box == same, box != same);
    printf("%d %d\n", box->value, box[1].value);
    const Box<Number> &constant = box;
    printf("%d\n", constant[1L].value);
    int n = 9;
    printf("%d %d %d\n", box(1), box(1, 2), box(&n));
    Outer outer{{{6}}};
    printf("%d\n", outer->value);
    printf("%d\n", apply(box, 2));
    printf("%d\n", different(a, b));
    Tagged t;
    Smaller s;
    s.bits = 2;
    s.tag = 7;
    t = s;
    printf("%lu %d\n", t.bits, t.tag);
    Ptr plain{3};
    t = plain;
    printf("%lu %d\n", t.bits, t.tag);
    return 0;
}
