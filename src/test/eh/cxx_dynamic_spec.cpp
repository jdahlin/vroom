// eh-std: -std=c++14
// C++14's [except.spec]/9: an exception a dynamic-exception-specification does not allow calls
// std::unexpected(), whose handler may throw one it allows ([except.unexpected]/2); one it allows
// (a derived class of a type listed, a pointer) passes through; throw() calls std::unexpected()
// too, whose handler throwing an int it does not allow terminates (clang: an empty LSDA filter).
namespace std {
using unexpected_handler = void (*)();
unexpected_handler set_unexpected(unexpected_handler) noexcept;
using terminate_handler = void (*)();
terminate_handler set_terminate(terminate_handler) noexcept;
}
extern "C" void _Exit(int);
extern "C" int fork();
extern "C" int waitpid(int, int *, int);

struct Base {
    int v;
};
struct Derived : Base {
    Derived(int x) { v = x; }
};
static int unexpected_calls;
static void replace() { unexpected_calls++; throw 7; }
void allowed(int k) throw(int, Base, const char *)
{
    if (k == 0)
        throw 1;
    if (k == 1)
        throw Derived(2);
    if (k == 2)
        throw "three";
    throw 4.0;
}
void none() throw() { throw 5; }
static void done()
{
    if (unexpected_calls == 2)
        _Exit(0);
    _Exit(1);
}
int main()
{
    std::set_unexpected(replace);
    try {
        allowed(0);
    } catch (int e) {
        if (e != 1)
            return 1;
    }
    try {
        allowed(1);
    } catch (Base &b) {
        if (b.v != 2)
            return 2;
    }
    try {
        allowed(2);
    } catch (const char *s) {
        if (s[0] != 't')
            return 3;
    }
    if (unexpected_calls)
        return 4;
    /* a double is not allowed: the unexpected handler throws an int, which is */
    try {
        allowed(3);
    } catch (int e) {
        if (e != 7 || unexpected_calls != 1)
            return 5;
    }
    int pid = fork();
    if (pid == 0) {
        std::set_terminate(done);
        none();
        _Exit(1);
    }
    int status = -1;
    waitpid(pid, &status, 0);
    return status == 0 ? 0 : 6;
}
