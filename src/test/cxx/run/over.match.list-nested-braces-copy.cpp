/* [over.match.list], [over.best.ics]/4: T v{{x}} with x a T: the copy or
   move constructor takes the parameter {x}, which is x itself (LLVM's
   LLT V2S64{{LLT::fixed_vector(2, ...)}}). */
class Low {
    int raw;

public:
    explicit constexpr Low() : raw(0) {}
    explicit constexpr Low(int a, int b) : raw(a * 10 + b) {}
    static Low make(int a, int b) { return Low(a, b); }
    int value() const { return raw; }
};

struct Counted {
    int copies;
    Counted(int c) : copies(c) {}
    Counted(const Counted &o) : copies(o.copies + 1) {}
};

int main()
{
    Low a{{Low::make(3, 4)}};
    if (a.value() != 34)
        return 1;
    Low b{a};
    Low c{{b}};
    if (c.value() != 34)
        return 2;
    Counted k(0);
    Counted m{{k}};
    if (m.copies != 1)
        return 3;
    return 0;
}
