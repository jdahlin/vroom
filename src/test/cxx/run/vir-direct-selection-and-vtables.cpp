// The direct VIR builder: if constexpr and if consteval ([stmt.if]/2, /4),
// init-statements of if and switch ([stmt.if]/3, [stmt.switch]/7) with a
// destructor at their end, a constructor's virtual table pointer stores
// ([class.cdtor]/4), pointer conversions to a base and back ([conv.ptr]/3,
// [expr.static.cast]/11) and between pointers and integers
// ([expr.reinterpret.cast]/4, /5).
/* cxx-run-vflags: -fvir-cxx=on */
int destroyed = 0;
struct Guard {
    int v;
    ~Guard() { destroyed += v; }
};

template <int N> int pick()
{
    if constexpr (N > 2)
        return N * 10;
    else
        return N;
}

constexpr int phase(int k)
{
    if consteval {
        return k;
    } else {
        return k + 1;
    }
}

int with_init(int x)
{
    if (Guard g{x}; g.v > 3)
        return g.v * 2;
    switch (int y = x + 1; y) {
    case 2:
        return 20;
    default:
        return y;
    }
}

struct A {
    long a = 1;
};
struct Shape {
    virtual int sides() { return 0; }
    long tag = 5;
};
struct Square : A, Shape {
    int sides() override { return 4; }
};

Shape *as_shape(Square *s) { return s; }
Square *as_square(Shape *s) { return static_cast<Square *>(s); }
unsigned long bits(Square *s) { return reinterpret_cast<unsigned long>(s); }
Square *from_bits(unsigned long v) { return reinterpret_cast<Square *>(v); }

int main()
{
    if (pick<1>() != 1 || pick<5>() != 50 || phase(destroyed) != 1)
        return 1;
    if (with_init(5) != 10 || destroyed != 5)
        return 2;
    if (with_init(1) != 20 || with_init(2) != 3 || destroyed != 8)
        return 3;
    Square sq;
    Shape *sh = as_shape(&sq);
    if (sh->sides() != 4 || sh->tag != 5 || as_square(sh) != &sq)
        return 4;
    if (as_shape(nullptr) != nullptr || as_square(nullptr) != nullptr)
        return 5;
    if (from_bits(bits(&sq)) != &sq)
        return 6;
    return 0;
}
