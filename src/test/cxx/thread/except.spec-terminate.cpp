/* [except.spec]/5, [except.terminate]/1.4: an exception that reaches the
   outermost block of a function that cannot throw (noexcept, a destructor)
   calls std::terminate; no handler further out sees it.  Each case runs in a
   child process whose terminate handler exits with 42 */
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

namespace std
{
using terminate_handler = void (*)();
terminate_handler set_terminate(terminate_handler) noexcept;
} // namespace std

static void may(int x)
{
    if (x)
        throw x;
}
struct Guard {
    ~Guard() {}
};
static void plain(int x) noexcept { may(x); }
static void thrown(int) noexcept
{
    Guard g;
    throw 1;
}
static void handled_other(int x) noexcept
{
    try {
        may(x);
    } catch (char) {
    }
}
struct Destroys {
    ~Destroys() { may(1); }
};
static void destructor(int) { Destroys d; }
struct Member {
    int v;
    Member(int x) noexcept : v(x) { may(x); }
};
static void constructor(int x) { Member m(x); }
template <class T> static void instantiated(T x) noexcept(sizeof(T) > 1)
{
    may(x);
}
static void templated(int x) { instantiated(x); }
static void caught_inside(int x) noexcept
{
    try {
        may(x);
    } catch (int) {
    }
}

static void quit() { _exit(42); }

static int status_of(void (*f)(int))
{
    fflush(stdout);
    pid_t child = fork();
    if (!child) {
        std::set_terminate(quit);
        try {
            f(1);
        } catch (...) {
            _exit(7);
        }
        _exit(0);
    }
    int status = 0;
    waitpid(child, &status, 0);
    if (!WIFEXITED(status))
        return -1;
    return WEXITSTATUS(status);
}

int main()
{
    void (*terminating[])(int) = {plain,      thrown,      handled_other,
                                  destructor, constructor, templated};
    int mismatches = 0;
    for (void (*f)(int) : terminating)
        if (status_of(f) != 42)
            mismatches++;
    if (status_of(caught_inside) != 0)
        mismatches++;
    printf("%d mismatches\n", mismatches);
    return mismatches != 0;
}
