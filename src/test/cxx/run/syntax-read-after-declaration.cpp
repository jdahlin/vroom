/* cxx-run-flags: -std=c++20 */
/* What a template keeps as written and reads again where it is instantiated,
   in a later declaration of the translation unit: by then the analysis has
   given back the syntax of the declarations before (SyntaxRelease), so each
   of these is kept when its template is analysed.  And a function's name is
   spelled from the declarator of its definition, as clang's is. */
extern "C" int printf(const char *, ...);
typedef int I;

struct Outside {
    void member(I a);
    template <class T> void pattern(T, I);
};
int between_declarations;
void Outside::member(int) { printf("%s\n", __PRETTY_FUNCTION__); }
template <class T> void Outside::pattern(T, int)
{
    printf("%s\n", __PRETTY_FUNCTION__);
}

/* [dcl.pre]/6: a static_assert of a class template and of a templated body */
template <class T> struct Sized {
    static_assert(sizeof(T) >= 1, "a complete type");
    friend int size_of(Sized) { return sizeof(T); }
    template <class U> friend struct Other;
};
template <class T> int checked(T t)
{
    static_assert(sizeof(T) <= 16, "small");
    return static_cast<int>(sizeof t);
}

/* a call whose callee depends on T: the default argument that names the
   caller is made where the caller is instantiated */
const char *here(const char *name = __builtin_FUNCTION()) { return name; }
template <class T> const char *dependent(T t, const char *name = __builtin_FUNCTION())
{
    return name;
}
template <class T> const char *caller(T t) { return dependent(t); }

/* a generic lambda of an ordinary function, called after it */
auto generic()
{
    return [](auto x) {
        printf("%s\n", __PRETTY_FUNCTION__);
        return x;
    };
}

/* a local class of a function template */
template <class T> int local(T t)
{
    /* (how its name spells the function it is in is not checked here) */
    struct Inside {
        const char *name() { return __PRETTY_FUNCTION__; }
    };
    printf("%d\n", Inside().name()[0] != 0);
    return static_cast<int>(sizeof t);
}

/* a member of a partial specialization, defined after it */
template <class T> struct Partial;
template <class T> struct Partial<T *> {
    const char *name();
};
int between_partial;
template <class T> const char *Partial<T *>::name() { return __PRETTY_FUNCTION__; }

/* [dcl.fct.def.default]: defaulted after its first declaration */
struct Defaulted {
    Defaulted(const char *name = __builtin_FUNCTION());
    const char *name;
};
Defaulted::Defaulted(const char *name) : name(name) {}
struct Holds {
    Holds();
    Defaulted held;
};
Holds::Holds() = default;

int main()
{
    Outside o;
    o.member(1);
    o.pattern(1.5, 2);
    Sized<int> s;
    printf("%d %d\n", size_of(s), checked('c'));
    printf("%s %s\n", here(), caller(1));
    auto g = generic();
    g(1);
    g('c');
    local(1L);
    printf("%s\n", Partial<int *>().name());
    printf("%s\n", Holds().held.name);
    return 0;
}
