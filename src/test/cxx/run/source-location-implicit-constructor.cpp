/* cxx-run-flags: -std=c++20 -w */
/* vtest-expect exit=0
   [ext:clang_source_location]: a source location that is the default argument
   of a member's copy constructor names the implicit constructor that calls
   it.  A template instantiated after the function a closure or a local class
   is in (std::function's) makes that one, and the name has that function's
   signature.  A function template around it is named with the types its
   parameters have, and not with "[T = ...]" ([impl.clang]) */
namespace std
{
struct source_location {
    struct __impl {
        const char *_M_file_name;
        const char *_M_function_name;
        unsigned _M_line;
        unsigned _M_column;
    };
};
} // namespace std

struct Place {
    const char *function;
    static consteval Place
    current(const std::source_location::__impl *p = __builtin_source_location())
    {
        return {p->_M_function_name};
    }
};

const char *seen;
struct Handle {
    Handle() {}
    Handle(const Handle &, Place at = Place::current()) { seen = at.function; }
    Handle(Handle &&, Place at = Place::current()) { seen = at.function; }
};

/* `text` is `expected`, where a # stands for "(lambda at file:line:column)" */
static bool is(const char *text, const char *expected)
{
    while (*expected) {
        if (*expected != '#') {
            if (*text++ != *expected++)
                return false;
            continue;
        }
        expected++;
        for (const char *p = "(lambda at "; *p; p++)
            if (*text++ != *p)
                return false;
        while (*text && *text != ')')
            text++;
        if (*text++ != ')')
            return false;
    }
    return !*text;
}

alignas(16) char storage[64];
inline void *operator new(__SIZE_TYPE__, char *p) { return p; }
template <class F> void copied(const F &f) { new (storage) F(f); }
template <class F> void moved(F &f) { new (storage) F(static_cast<F &&>(f)); }

namespace space
{
typedef int Number;
template <class T> struct Box {};
} // namespace space

struct Loader {
    int closure(int, const space::Box<int> &);
    int local(space::Number) const;
};
int Loader::closure(int, const space::Box<int> &)
{
    Handle handle;
    auto call = [handle = handle](int) {};
    copied(call);
    if (!is(seen, "auto Loader::closure(int, const space::Box<int> &)::"
                  "(lambda)::#(const # &)"))
        return 1;
    moved(call);
    if (!is(seen, "auto Loader::closure(int, const space::Box<int> &)::"
                  "(lambda)::#(# &&)"))
        return 2;
    return 0;
}
int Loader::local(space::Number) const
{
    struct Local {
        Handle handle;
    } object;
    copied(object);
    if (!is(seen, "Loader::local(space::Number)::Local::Local(const Local &)"))
        return 3;
    return 0;
}

int nested()
{
    int result = 0;
    auto outer = [&result](int) {
        Handle handle;
        auto inner = [handle] {};
        copied(inner);
        if (!is(seen, "auto nested()::(lambda)::operator()(int)::"
                      "(lambda)::#(const # &)"))
            result = 4;
    };
    outer(1);
    return result;
}

template <class T, class... Ts>
int in_template(T, space::Box<T> *, space::Number, Ts...)
{
    Handle handle;
    auto call = [handle] {};
    copied(call);
    if (!is(seen, "auto in_template(char, space::Box<char> *, space::Number, "
                  "long, Loader)::(lambda)::#(const # &)"))
        return 5;
    struct Local {
        Handle handle;
        const char *name() { return __PRETTY_FUNCTION__; }
    } object;
    copied(object);
    if (!is(seen, "in_template(char, space::Box<char> *, space::Number, "
                  "long, Loader)::Local::Local(const Local &)"))
        return 6;
    if (!is(object.name(),
            "const char *in_template(char, space::Box<char> *, space::Number, "
            "long, Loader)::Local::name()"))
        return 7;
    return 0;
}

template <class T> struct Holder {
    template <class U> int member(U, T, Holder)
    {
        Handle handle;
        auto call = [handle] {};
        copied(call);
        if (!is(seen, "auto Holder<int>::member(long, int, Holder<int>)::"
                      "(lambda)::#(const # &) [T = int]"))
            return 8;
        return 0;
    }
};

int main()
{
    if (int failed = Loader().closure(1, {}))
        return failed;
    if (int failed = Loader().local(1))
        return failed;
    if (int failed = nested())
        return failed;
    if (int failed = in_template('a', static_cast<space::Box<char> *>(0), 1, 2L,
                                 Loader()))
        return failed;
    return Holder<int>().member(1L, 2, {});
}
