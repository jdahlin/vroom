/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.inst]/3, /4: a class template specialization has the declarations
   of its static data members and scoped member enumerations, their
   definitions where they are needed */
static int initialized;
static int count() { return ++initialized; }

template <class T> struct Holder {
    static constexpr int size = T::value;
    static inline int unused = T::value;
    static inline int counted = count();
    static inline int never = count();
    static constexpr int table[] = {static_cast<int>(sizeof(T)), 2, 3};
    enum class Kind { first = T::value, second };
    static int f() { return 1; }
};

/* an explicit instantiation declaration leaves a constant's value */
template <class T> struct Elsewhere {
    static constexpr int size = static_cast<int>(sizeof(T));
};
extern template struct Elsewhere<int>;

struct Four {
    static constexpr int value = 4;
};
template <class T> struct Ordered {
    static constexpr int a = static_cast<int>(sizeof(T));
    static constexpr int b = a * 2;
    int bytes[b];
    enum class E : short { x = b, y = x + a };
    E get() const { return E::y; }
};

enum class Also { z };
template <class T> struct Used {
    enum class Kind { first = T::value, second };
};

int main()
{
    Holder<int> none;
    (void)none;
    if (Holder<int>::f() != 1 || initialized != 1)
        return 1;
    decltype(sizeof(int[Holder<Four>::size])) n = sizeof(int[Holder<Four>::size]);
    if (n != 4 * sizeof(int))
        return 2;
    if (sizeof(Holder<char>::table) != 3 * sizeof(int) ||
        Holder<char>::table[0] != 1)
        return 3;
    if (Holder<long>::counted != 1 || initialized != 1)
        return 4;
    if (static_cast<int>(Holder<Four>::Kind::second) != 5)
        return 5;
    if (Elsewhere<int>::size != sizeof(int))
        return 6;
    Ordered<int> o;
    if (sizeof o.bytes != 8 * sizeof(int) || static_cast<int>(o.get()) != 12)
        return 7;
    using Kind = Used<Four>::Kind;
    Kind k{};
    {
        using enum Used<Four>::Kind;
        k = second;
    }
    if (static_cast<int>(k) != 5)
        return 8;
    return 0;
}
