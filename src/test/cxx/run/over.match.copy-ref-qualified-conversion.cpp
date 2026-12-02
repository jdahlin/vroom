// [over.match.copy]/1.2, [over.match.funcs]/4: ref-qualified conversion
// functions for an lvalue and an rvalue source (abseil's StatusBuilder)

struct Status {
    Status(int x) : c(x) {}
    Status(const Status &) = default;
    int c;
};

struct Builder {
    operator Status() const & { return Status(st); }
    operator Status() && { return Status(st + 100); }
    int st;
};

struct OnlyLvalue {
    operator Status() & { return Status(7); }
};

static int from_lvalue(const Builder &b) { return static_cast<Status>(b).c; }
static int from_rvalue(Builder b) {
    return static_cast<Status>(static_cast<Builder &&>(b)).c;
}

int main()
{
    Builder b{3};
    if (from_lvalue(b) != 3)
        return 1;
    if (from_rvalue(b) != 103)
        return 2;
    Status s = b;
    if (s.c != 3)
        return 3;
    OnlyLvalue o;
    Status t = o;
    if (t.c != 7)
        return 4;
    return 0;
}
