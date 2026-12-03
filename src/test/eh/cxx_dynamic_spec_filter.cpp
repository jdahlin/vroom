// eh-std: -std=c++14
// A dynamic-exception-specification is an LSDA filter, as clang's: C++14's [except.spec]/9 and
// [except.handle]/9.  An exception the specification allows that nothing catches terminates before
// any unwinding (the function's destructors do not run); one it does not allow unwinds the function
// (its destructors run) and then calls std::unexpected(); an unexpected handler that throws one the
// specification does not allow gets std::bad_exception in its place when the specification lists it
// (C++14's [except.unexpected]/3), and std::terminate() otherwise.
namespace std {
class exception {
  public:
    exception() noexcept {}
    virtual ~exception() noexcept;
    virtual const char *what() const noexcept;
};
class bad_exception : public exception {
  public:
    bad_exception() noexcept {}
    ~bad_exception() noexcept override;
    const char *what() const noexcept override;
};
using unexpected_handler = void (*)();
unexpected_handler set_unexpected(unexpected_handler) noexcept;
using terminate_handler = void (*)();
terminate_handler set_terminate(terminate_handler) noexcept;
} // namespace std
extern "C" void _Exit(int);
extern "C" int fork();
extern "C" int waitpid(int, int *, int);

static int destroyed, unexpected_calls;
struct Local {
    ~Local() { destroyed++; }
};
static void thrower(int k)
{
    Local inner;
    if (k == 0)
        throw 1;
    if (k == 1)
        throw 2.0;
    throw 'c';
}
void allows_int(int k) throw(int)
{
    Local outer;
    thrower(k);
}
void with_bad_exception(int k) throw(int, std::bad_exception)
{
    Local outer;
    thrower(k);
}
static void rethrow() { unexpected_calls++; throw; }
static void throw_char() { unexpected_calls++; throw 'x'; }
static void exit_destroyed() { _Exit(10 + destroyed); }

/* the status of a child running f with the terminate handler exit_destroyed */
static int child(void (*f)())
{
    int pid = fork();
    if (pid == 0) {
        std::set_terminate(exit_destroyed);
        f();
        _Exit(1);
    }
    int status = -1;
    waitpid(pid, &status, 0);
    return (status >> 8) & 0xff;
}
/* allowed, not caught: terminate before unwinding, no destructor runs */
static void allowed_uncaught() { allows_int(0); }
/* not allowed, not caught: both destructors run, then unexpected's default, terminate */
static void disallowed_uncaught() { allows_int(1); }
/* the unexpected handler throws what is not allowed either, no bad_exception: terminate */
static void unexpected_throws_disallowed()
{
    std::set_unexpected(throw_char);
    try {
        allows_int(1);
    } catch (...) {
        _Exit(2);
    }
}

int main()
{
    if (child(allowed_uncaught) != 10)
        return 1;
    if (child(disallowed_uncaught) != 12)
        return 2;
    if (child(unexpected_throws_disallowed) != 12)
        return 3;
    /* allowed and caught: unwound as usual */
    try {
        allows_int(0);
    } catch (int e) {
        if (e != 1 || destroyed != 2)
            return 4;
    }
    /* rethrown by the unexpected handler, not allowed: std::bad_exception */
    std::set_unexpected(rethrow);
    destroyed = 0;
    try {
        with_bad_exception(1);
    } catch (std::bad_exception &) {
        if (unexpected_calls != 1 || destroyed != 2)
            return 5;
    } catch (...) {
        return 6;
    }
    /* the unexpected handler throws another it does not allow: std::bad_exception */
    std::set_unexpected(throw_char);
    try {
        with_bad_exception(2);
        return 7;
    } catch (std::bad_exception &) {
        if (unexpected_calls != 2)
            return 8;
    }
    return 0;
}
