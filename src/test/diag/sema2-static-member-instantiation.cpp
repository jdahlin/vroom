/* [temp.inst]/3, /4: errors of a static data member's initializer and of a
   scoped member enumeration's enumerator-list are where they are first
   needed, none of them with the class */
/* diag-vxx-flags: -std=c++20 -fsema2 */
template <class T> struct Read {
    static constexpr int x = T::value;
};
Read<int> declared;
int used = Read<int>::x;

template <class T> struct Bound {
    static constexpr int x = T::value;
};
static_assert(Bound<char>::x == 1);

template <class T> struct Enumerated {
    enum class E { v = T::value };
};
Enumerated<int> also_declared;
Enumerated<int>::E opaque;
int named = static_cast<int>(Enumerated<long>::E::v);

struct Runtime {
    static int get();
};
template <class T> struct Constant {
    static constexpr int x = T::get();
};
int *where = nullptr;
const int *address = &Constant<Runtime>::x;

/* a non-inline const one's initializer is part of its declaration */
template <class T> struct Declared {
    static const int x = T::value;
};
Declared<int> with_class;
