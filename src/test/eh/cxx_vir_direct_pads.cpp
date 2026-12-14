// eh-vflags: -fvir-cxx=only
// -fvir-cxx=only: locals destroyed when a call throws ([except.ctor]/3)
// through landing pads built directly, and std::terminate when an exception
// would leave a noexcept function ([except.spec]/5)
extern "C" void exit(int);
namespace std
{
typedef void (*terminate_handler)();
terminate_handler set_terminate(terminate_handler) noexcept;
} // namespace std
int order[8], n;
struct Mark {
    int id;
    Mark(int i) noexcept : id(i)
    {
    }
    ~Mark()
    {
        order[n++] = id;
    }
};
[[gnu::noinline]] void thrower(int x)
{
    if (x)
        throw x;
}
void nested(int x)
{
    Mark a(1);
    thrower(0);
    {
        Mark b(2);
        thrower(0);
        Mark c(3);
        thrower(x);
    }
    thrower(0);
}
[[gnu::noinline]] void sealed(int x) noexcept
{
    thrower(x);
}
void done()
{
    exit(0);
}
int main()
{
    try {
        nested(7);
        return 1;
    } catch (int v) {
        if (v != 7 || n != 3 || order[0] != 3 || order[1] != 2 || order[2] != 1)
            return 2;
    }
    std::set_terminate(done);
    sealed(1);
    return 3;
}
