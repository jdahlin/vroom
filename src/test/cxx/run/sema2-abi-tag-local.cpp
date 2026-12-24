//% flags -fsema2 -std=c++20
// [impl.clang]: a static variable, a member of a local class and a closure's call operator have the ABI
// tags of their types that the enclosing function's encoding does not spell: a namespace's (libstdc++'s
// __cxx11) is not spelled there.  Two compilers that disagree make two of one variable.
extern "C" int printf(const char *, ...);
namespace lib
{
inline namespace v2 __attribute__((abi_tag("new")))
{
struct String {
    int length = 0;
};
template <class T> struct Box {
};
enum Kind { none };
} // namespace v2
} // namespace lib
struct __attribute__((abi_tag("A"))) Outer {
    int length = 0;
};
template <class T> T &kept(T)
{
    static T value;
    value.length++;
    return value;
}
inline int tagged(Outer)
{
    static Outer value;
    static lib::String other;
    return ++value.length + ++other.length;
}
template <class T> int local(T t)
{
    struct Local {
        T member(T)
        {
            static T value;
            value.length++;
            return value;
        }
    };
    auto closure = [] {
        static lib::String value;
        value.length += 2;
        return value;
    };
    return closure().length + Local().member(t).length;
}
template <template <class> class> struct Takes {
};
template <auto> struct Value {
};
lib::String of_template(Takes<lib::Box>) { return {}; }
Takes<lib::Box> template_of() { return {}; }
Value<lib::none> value_of() { return {}; }

int main()
{
    kept(lib::String());
    kept(Outer());
    tagged({});
    of_template(template_of());
    value_of();
    printf("%d %d %d %d %d\n", kept(lib::String()).length, kept(Outer()).length, tagged({}),
           local(lib::String()), local(Outer()));
}
