/* [ext.clang] #pragma pack and a class with virtual functions: the virtual
   table pointer's, the bases' and the members' alignment are capped (V8's
   String::Match, nested in a class declared under pack(4)) */
extern "C" int printf(const char *, ...);

#pragma pack(push, 4)
struct Match {
    virtual long get() { return value; }
    char c = 1;
    long value = 40;
};

struct Small {
    virtual int f() { return 1; }
};

struct Derived : Match {
    char d = 2;
    long get() override { return value + d; }
};

struct Plain {
    int x = 3;
};

struct After : Plain {
    virtual long g() { return x + y; }
    long y = 4;
};
#pragma pack(pop)

struct In {
    char before;
    Small small;
    char between;
    Match match;
    char after;
};

static long call(Match &m) { return m.get(); }

int main()
{
    printf("%zu %zu %zu %zu\n", sizeof(Match), alignof(Match), sizeof(Small),
           alignof(Small));
    printf("%zu %zu %zu %zu\n", sizeof(Derived), alignof(Derived),
           sizeof(After), alignof(After));
    printf("%zu %zu %zu %zu\n", sizeof(In), __builtin_offsetof(In, small),
           __builtin_offsetof(In, match), __builtin_offsetof(In, after));
    In in{};
    in.after = 9;
    Derived d;
    After a;
    Derived array[3];
    printf("%ld %ld %ld %ld %d\n", call(in.match), call(d), a.g(),
           call(array[2]), in.small.f() + in.after);
    return 0;
}
