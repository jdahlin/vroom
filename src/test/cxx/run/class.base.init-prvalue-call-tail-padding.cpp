// [dcl.init]/17.6.1, [class.copy.elision]/1: a member initialized from a
// call's prvalue is that call's result object, even when its class has tail
// padding (LLVM's AssumptionCache, whose value handles hold their own
// addresses: copied from a temporary they pointed at the stack).
extern "C" int printf(const char *, ...);

struct Inner {
    Inner *self;
    Inner() : self(this) {}
    Inner(Inner &&) : self(this) {}
    Inner(const Inner &) : self(this) {}
};

struct Cache {
    Inner in;
    bool scanned = false;
    Cache(bool s) : scanned(s) {}
};

Cache run(bool s) { return Cache(s); }

struct Holder {
    void *a;
    Cache result;
    int after;
    Holder() : a(nullptr), result(run(true)), after(7) {}
};

struct Overlapping {
    [[no_unique_address]] Cache result;
    char tail;
    Overlapping() : result(run(true)), tail('t') {}
};

template <typename... Extra> struct Model {
    void *destroy;
    Cache result;
    Model(Extra &&...extra) : destroy(nullptr), result(run(extra...)) {}
};

int main()
{
    int bad = 0;
    Holder *h = new Holder;
    if (h->result.in.self != &h->result.in || !h->result.scanned ||
        h->after != 7)
        bad |= 1;
    Overlapping o;
    if (o.result.in.self != &o.result.in || !o.result.scanned ||
        o.tail != 't')
        bad |= 2;
    Model<bool> m(true);
    if (m.result.in.self != &m.result.in)
        bad |= 4;
    printf("%d\n", bad);
    delete h;
    return bad;
}
