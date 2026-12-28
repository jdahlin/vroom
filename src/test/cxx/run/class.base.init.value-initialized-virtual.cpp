// cxx-run-flags: -std=c++23
// [class.base.init]/7, [dcl.init]/8.2: `Base()` in a mem-initializer
// value-initializes a base class whose implicit constructor is not trivial:
// zeroed, then constructed, its virtual base classes left to the most derived
// object (LibreOffice's animcore.cxx)
extern "C" int printf(const char *, ...);

struct Virtual {
    int v;
    Virtual(int n = 7) : v(n) { printf("Virtual(%d)\n", n); }
};
struct Implicit : virtual Virtual {
    int zeroed;
    long also[3];
    virtual int get() { return v + zeroed; }
};
struct Derived : Implicit {
    int own;
    Derived() : Virtual(40), Implicit(), own(2) {}
    int get() override { return v + zeroed + own; }
};
struct More : Derived {
    char tail;
    More() : Virtual(50), Derived(), tail(1) {}
};

inline void *operator new(decltype(sizeof 0), void *at) noexcept { return at; }

template <class T> T *made(unsigned char (&at)[sizeof(T)])
{
    for (unsigned char &byte : at)
        byte = 0xaa;
    return ::new (static_cast<void *>(at)) T;
}

int main()
{
    alignas(Derived) unsigned char one[sizeof(Derived)];
    alignas(More) unsigned char two[sizeof(More)];
    Implicit *a = made<Derived>(one), *b = made<More>(two);
    printf("%d %d %d\n", a->get(), a->zeroed, static_cast<int>(a->also[2]));
    printf("%d %d %d\n", b->get(), b->zeroed, static_cast<int>(b->also[2]));
}
