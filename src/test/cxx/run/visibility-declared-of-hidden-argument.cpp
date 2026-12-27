/* cxx-run-flags: -fvisibility=hidden */
/* cxx-run-units: visibility-declared-of-hidden-argument-2.cpp */
/* [impl.clang]: -fvisibility=hidden is of what is defined here.  A
   specialization of a hidden type that another unit defines is not hidden,
   unless an attribute hides the type (libstdc++'s codecvt<wchar_t, char,
   mbstate_t>, defined in the library, did not link) */
extern "C" int printf(const char *, ...);
struct state {
};
struct __attribute__((visibility("hidden"))) hidden {
};
namespace library __attribute__((visibility("default")))
{
template <class T> struct facet {
    static int id;
    static int get();
    static int here()
    {
        return 1;
    }
    template <class U> static int member();
};
template <class T> int function();
template <class T> extern int variable;
template <> struct facet<state> {
    static int id;
    static int get();
};
}
template <class T> struct outside {
    static int get();
};
extern template struct library::facet<state *>;
int main()
{
    using namespace library;
    printf("%d %d %d\n", facet<state>::id, facet<state>::get(),
           facet<state *>::get());
    printf("%d %d %d\n", facet<state *>::id, facet<state **>::here(),
           facet<state **>::get());
    printf("%d %d %d\n", function<state>(), variable<state>,
           facet<int>::member<state>());
    printf("%d %d\n", outside<state>::get(), facet<hidden>::get());
}
