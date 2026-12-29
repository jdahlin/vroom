/* cxx-run-requires: os=linux */
/* (Microsoft's ABI and WebAssembly have no dynamic exception specification filters) */
//% skip when=os:emscripten why=the target has no exception filters
//% flags -std=c++14 -Wno-deprecated -fexceptions
/* [except.spec] (C++14)/9: "Whenever an exception is thrown and the search
   for a handler encounters the outermost block of a function with an
   exception specification that does not allow the exception, then ... the
   function std::unexpected() is called" */
namespace std
{
typedef void (*handler)();
handler set_unexpected(handler) noexcept;
handler set_terminate(handler) noexcept;
struct exception {
    virtual ~exception() noexcept;
    virtual const char *what() const noexcept;
};
struct bad_exception : exception {
    ~bad_exception() noexcept;
    const char *what() const noexcept;
};
} // namespace std
#include <stdlib.h>

struct Base { virtual ~Base() {} };
struct Derived : Base {};
struct Other { int value; };

static int destroyed;
struct Guard { ~Guard() { destroyed++; } };

static void raise(int what)
{
    if (what == 1)
        throw Derived();
    if (what == 2)
        throw Other{7};
    if (what == 3)
        throw 42;
}

void allows_base(int what) throw(Base)
{
    Guard guard;
    raise(what);
}
void allows_two(int what) throw(const Base &, int)
{
    Guard guard;
    try {
        raise(what);
    } catch (Other &) {
        throw 1;
    }
}
void allows_none(int what) throw() { raise(what); }
void allows_bad(int what) throw(Base, std::bad_exception) { raise(what); }
template <class... T> void allows(int what) throw(T...) { raise(what); }
template <class T> struct Holder {
    void member(int what) throw(T);
};
template <class T> void Holder<T>::member(int what) throw(T) { raise(what); }
/* (a caller's handler around an inlined copy) */
static inline __attribute__((always_inline)) void inlined(int what) throw(Base)
{
    raise(what);
}

static int unexpected_calls;
static void translate()
{
    unexpected_calls++;
    throw Derived();
}
static void translate_wrongly()
{
    unexpected_calls++;
    throw 'c';
}
static void leave() { exit(unexpected_calls == 9 ? 0 : 1); }

template <class F> static int result(F f, int what)
{
    try {
        f(what);
        return 0;
    } catch (Base &) {
        return 1;
    } catch (Other &other) {
        return other.value;
    } catch (int i) {
        return i;
    } catch (std::bad_exception &) {
        return 99;
    }
}

int main()
{
    std::set_unexpected(translate);
    std::set_terminate(leave);
    if (result(allows_base, 0) != 0 || result(allows_base, 1) != 1 ||
        unexpected_calls != 0 || destroyed != 2)
        return 2;
    if (result(allows_base, 2) != 1 || unexpected_calls != 1 || destroyed != 3)
        return 3;
    if (result(allows_two, 2) != 1 || result(allows_two, 3) != 42 ||
        unexpected_calls != 1)
        return 4;
    if (result(allows<Other>, 2) != 7 || result(allows<Base, Other>, 3) != 1 ||
        unexpected_calls != 2)
        return 5;
    Holder<Base> holder;
    auto member = [&](int what) { holder.member(what); };
    if (result(member, 1) != 1 || result(member, 3) != 1 ||
        unexpected_calls != 3)
        return 6;
    auto lambda = [](int what) throw(Other, Base) { raise(what); };
    if (result(lambda, 2) != 7 || result(lambda, 3) != 1 ||
        unexpected_calls != 4)
        return 7;
    try {
        inlined(1);
        return 8;
    } catch (Base &) {
    }
    try {
        inlined(2);
        return 9;
    } catch (Base &) {
    }
    if (unexpected_calls != 5)
        return 10;
    std::set_unexpected(translate_wrongly);
    if (result(allows_bad, 2) != 99 || unexpected_calls != 6)
        return 11;
    std::set_unexpected(translate);
    if (result(allows_bad, 3) != 1 || unexpected_calls != 7)
        return 12;
    if (result(allows_base, 3) != 1 || result(allows_none, 0) != 0)
        return 13;
    if (destroyed != 6)
        return 14;
    allows_none(3);
    return 15;
}
