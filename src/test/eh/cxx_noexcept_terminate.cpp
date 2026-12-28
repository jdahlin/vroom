//% skip when=os:emscripten why=needs fork: a WebAssembly module is one process
// [except.spec]/5: an exception that reaches the outermost block of a function with a non-throwing
// exception specification calls std::terminate: noexcept(constant-expression) true, a destructor's
// implicit one ([except.spec]/8), a function-try-block's handler that rethrows in a noexcept
// function; noexcept(false) lets it through.  Each case that terminates runs in a child process.
namespace std {
using terminate_handler = void (*)();
terminate_handler set_terminate(terminate_handler) noexcept;
}
extern "C" void _Exit(int);
extern "C" int fork();
extern "C" int waitpid(int, int *, int);

static void thrower() { throw 1; }
template <class T> void conditional() noexcept(sizeof(T) == 4) { thrower(); }
struct Throwing {
    ~Throwing() { thrower(); }
};
void rethrowing() noexcept
try {
    thrower();
} catch (int) {
    throw;
}
static void done() { _Exit(0); }
// whether case k terminates
static bool terminates(int k)
{
    int pid = fork();
    if (pid == 0) {
        std::set_terminate(done);
        if (k == 0)
            conditional<int>();
        if (k == 1) {
            Throwing t;
        }
        if (k == 2)
            rethrowing();
        _Exit(1);
    }
    int status = -1;
    waitpid(pid, &status, 0);
    return status == 0;
}
int main()
{
    try {
        conditional<char>();
        return 1;
    } catch (int) {
    }
    for (int k = 0; k < 3; k++)
        if (!terminates(k))
            return 10 + k;
    return 0;
}
