// -fvisibility=hidden is of this unit's types and definitions: a specialization that another unit
// defines is hidden by an attribute, its own or a template argument's, not by an argument's class
// having none (as clang).  Boost.Serialization derives from codecvt<char, char, mbstate_t>, which
// was hidden and not found in the C++ library.
struct Plain {};
struct __attribute__((visibility("hidden"))) Hidden {};
namespace library __attribute__((visibility("default"))) {
template <class T> struct Facet {
    Facet(int);
    static int id;
};
template <> struct Facet<Plain> {
    Facet(int);
    static int id;
};
template <> struct Facet<Hidden> {
    Facet(int);
    static int id;
};
template <class T> void run(T);
template <> void run(Plain);
template <> void run(Hidden);
extern template void run(Plain *);
}
extern template struct library::Facet<Plain *>;
template <class T> struct Global {
    Global(int);
    static int id;
};
extern template struct Global<Plain>;
extern template struct Global<Hidden>;
int use()
{
    library::Facet<Plain> a(1);
    library::Facet<Hidden> b(1);
    library::Facet<Plain *> c(1);
    Global<Plain> d(1);
    Global<Hidden> e(1);
    library::run(Plain());
    library::run(Hidden());
    library::run(static_cast<Plain *>(nullptr));
    return a.id + b.id + c.id + d.id + e.id;
}
