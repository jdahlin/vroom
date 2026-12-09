// [except.handle]: a try block in the body of a destructor with members to
// destroy, as libc++'s ~basic_filebuf has it
/* cxx-run-flags: -fexceptions */
/* cxx-run-vflags: -fvir-cxx=only */
/* cxx-run-symbols-differ: vcc names its LSDA and personality reference
   differently */
extern "C" int printf(const char *, ...);

__attribute__((noinline)) void may(int x)
{
    if (x)
        throw x;
}

struct Member {
    ~Member() { printf("member\n"); }
};

struct Base {
    virtual ~Base() { printf("base\n"); }
};

struct Quiet : Base {
    Member m;
    int x;
    Quiet(int x) : x(x) {}
    ~Quiet()
    {
        try {
            may(x);
            printf("quiet\n");
        } catch (...) {
            printf("caught\n");
        }
    }
};

int main()
{
    {
        Quiet a{0};
        Quiet b{1};
    }
    return 0;
}
