/* vtest debug-values: what a class or function may hold beyond values.cpp:
   bit-fields, anonymous unions, vectors, nested and local classes,
   lambdas, handlers, nodebug */
template <class T, int N = 2> struct Outer {
    struct Inner {
        T first;
        enum Kind { none, some = 5 } kind;
    };
    Inner held[N];
    static inline int made = 3;
};

struct Packed {
    unsigned low : 3;
    int middle : 7;
    bool set : 1;
    union {
        int whole;
        char part[4];
    };
    long long after;
};

struct Method {
    int base;
    int add(int n) { return base + n; }
    virtual ~Method() = default;
};

typedef float four __attribute__((vector_size(16)));
int unseen __attribute__((nodebug)) = 1;

template <class T> __attribute__((noinline)) static T twice(T value)
{
    struct Local {
        T kept;
    } local{value};
    T result = local.kept + value;
    return result;
}

__attribute__((noinline)) static int work(Packed p, int (&row)[3], Method &m)
{
    Outer<short>::Inner inner{4, Outer<short>::Inner::some};
    Outer<char, 1> single{};
    int Packed::*member = nullptr;
    int (Method::*method)(int) = &Method::add;
    int (*plain)(int) = twice<int>;
    four lanes = {1, 2, 3, 4};
    __int128 wide = 77;
    decltype(nullptr) nothing = nullptr;
    char text[] = "abc";
    auto closure = [&row, p](int i) { return row[i] + p.whole; };
    bool truth = closure(1) == 22;
    long double extended = 2.5L;
    char16_t unit = u'x';

    try {
        throw 5;
    } catch (int thrown) {
        int total = thrown + (m.*method)(1) + plain(2) + (int)lanes[1];
        total += (int)wide + unseen + text[0] + unit + inner.first + truth;
        total += (nothing == nullptr) + (member == nullptr) + (int)extended;
        return total + single.held[0].kind; /* STOP */
    }
}

int main()
{
    Packed p{};
    p.low = 5;
    p.middle = -9;
    p.set = true;
    p.whole = 20;
    p.after = 1LL << 40;
    int row[3] = {1, 2, 3};
    Method m;
    m.base = 8;
    return work(p, row, m) == 0;
}
/* PRINT p row inner.first single.held[0].first plain lanes wide text truth extended thrown total m.base p.whole p.part[0] closure unseen */
/* WHATIS inner single row wide extended twice<int> work */
