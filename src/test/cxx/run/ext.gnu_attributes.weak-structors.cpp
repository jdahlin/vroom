// cxx-run-flags: -std=c++23 -fno-rtti
// [ext:gnu_attributes]: every symbol of a weak constructor or destructor is
// weak: the complete, base and deleting ones, defined here or another unit's
extern "C" int printf(const char *, ...);

struct Base {
    virtual void query() { printf("Base\n"); }
};
struct Other {
    virtual ~Other() {}
};
struct Defined : Other, virtual Base {
    __attribute__((weak)) Defined();
    __attribute__((weak)) ~Defined();
};
Defined::Defined() { printf("made\n"); }
Defined::~Defined() { printf("destroyed\n"); }
struct Simple {
    __attribute__((weak)) Simple(int n);
    __attribute__((weak)) virtual ~Simple();
    int n;
};
Simple::Simple(int n) : n(n) {}
Simple::~Simple() { printf("%d\n", n); }
struct Missing {
    __attribute__((weak)) Missing();
    __attribute__((weak)) ~Missing();
    int n;
};

int main(int argc, char **)
{
    if (argc > 100)
        Missing missing;
    Defined defined;
    defined.query();
    Simple simple(3);
    Other *other = new Defined;
    delete other;
}
