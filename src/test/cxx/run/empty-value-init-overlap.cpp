// [intro.object]/8: an empty base's byte is the key's (LLVM's DenseSetPair);
// value-initializing the empty object, by placement new or as a base or a
// [[no_unique_address]] member, must store nothing over it.
void *operator new(decltype(sizeof 0), void *p) noexcept { return p; }

extern "C" int printf(const char *, ...);

struct Empty {};

struct Pair : Empty {
    unsigned key;
    Empty &second() { return *this; }
};

struct Base : Empty {
    unsigned key;
    Base(unsigned k) : key(k) {}
};

struct Derived : Base {
    Derived() : Base(0x12345678) { ::new (static_cast<Empty *>(this)) Empty(); }
};

struct Member {
    [[no_unique_address]] Empty e;
    unsigned key;
};

int main()
{
    int bad = 0;
    Pair p;
    p.key = 0x12345678;
    ::new (&p.second()) Empty();
    if (p.key != 0x12345678)
        bad |= 1;
    Pair r;
    r.key = 0xabcdef01;
    ::new (&r.second()) Empty{};
    if (r.key != 0xabcdef01)
        bad |= 2;
    Derived d;
    if (d.key != 0x12345678)
        bad |= 4;
    Member m;
    m.key = 0x55aa55aa;
    ::new (&m.e) Empty();
    if (m.key != 0x55aa55aa)
        bad |= 8;
    printf("%d\n", bad);
    return bad;
}
