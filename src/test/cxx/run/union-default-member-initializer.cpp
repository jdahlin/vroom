// [class.default.ctor]/2.2, [class.base.init]/9: a union with a default member
// initializer is default-constructed through that member alone, although
// another variant member has no default constructor.
struct R {
    R(int v) : value(v) {}
    int value;
};

union U {
    R r;
    unsigned char bytes[sizeof(R)] = {};
};

struct S {
    constexpr S() {}
    bool initialized = false;
    union {
        R instance;
        unsigned char buffer[sizeof(R)] = {};
    };
};

S global;

__attribute__((noinline)) void dirty()
{
    volatile unsigned char fill[256];
    for (int i = 0; i < 256; i++)
        fill[i] = 0xa5;
}

int main()
{
    dirty();
    U u;
    S s;
    for (unsigned i = 0; i < sizeof(R); i++)
        if (u.bytes[i] || s.buffer[i] || global.buffer[i])
            return 1;
    return 0;
}
