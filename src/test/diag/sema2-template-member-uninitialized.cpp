/* diag-vxx-flags: -std=c++20 */
/* [dcl.init]/7, [dcl.constexpr]/10: a const static data member that its
   class template writes without an initializer, of a type that needs one,
   where the member is used; /8 of a mem-initializer: only its own
   braced-init-list's temporaries are bound to the member */
struct N {
    int i;
};
template <class T> struct InClass {
    static constexpr T x;
};
template <class T> struct Inline {
    static inline const T x;
};
template <class T> struct Redeclared {
    static const T x;
};
template <class T> constexpr T Redeclared<T>::x;

const int *a = &InClass<int>::x;
const N *b = &InClass<N>::x;
const int *c = &Inline<int>::x;
const N *d = &Inline<N>::x;
const int *e = &Redeclared<int>::x;
InClass<long> unused;

/* (used before its definition: clang lets an integer's through and then
   defines no symbol for it) */
template <class T> struct Later {
    static const T x;
};
const int *f = &Later<int>::x;
template <class T> const T Later<T>::x;

struct Loud {
    Loud(char c);
    ~Loud();
};
struct Holds {
    const Loud &loud;
};
struct List {
    Holds h;
    List() : h({'a'}) {}
};
struct Parentheses {
    Holds h;
    Parentheses() : h('a') {}
};
struct Written {
    Holds h;
    Written() : h(Holds{'a'}) {}
};
struct Braces {
    Holds h;
    Braces() : h{'a'} {}
};
