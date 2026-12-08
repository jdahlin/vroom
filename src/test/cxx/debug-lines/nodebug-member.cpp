// bench/cxx-debug-lines.py: nodebug on a member function's definition outside
// its class, and on data members (clang ignores it on a non-static one): the
// definitions are accepted, and the inlined member has no rows of its own
struct C {
    inline int f(int x);
    int y __attribute__((nodebug));
    static int z __attribute__((nodebug));
};

__attribute__((always_inline, nodebug)) inline int C::f(int x)
{
    int t = x * 3; // norow
    return t + y; // norow
}

int C::z;

int g(C &c)
{
    return c.f(c.y) + C::z; // row
}
