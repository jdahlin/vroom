//% skip when=os:windows why=an enumeration without a base is an int there, whatever its enumerators are
/* [dcl.init.list]/7: a conversion "from an integer type or unscoped
   enumeration type" to a floating-point type, or to an integer type that
   cannot represent all its values, is narrowing, and so is one from a
   pointer-to-member type to bool (Qt's connect without narrowing,
   tst_qobject.cpp's checkArgumentsForNarrowing). */
template <class T> T &&make();
template <class T> struct One {
    T held[1];
};
template <class From, class To>
concept Element = requires { One<To>{{make<From>()}}; };
template <class From, class To>
concept Scalar = requires { To{make<From>()}; };
template <class From, class To>
constexpr bool fits = Element<From, To> &&Scalar<From, To>;
template <class From, class To>
constexpr bool narrows = !Element<From, To> && !Scalar<From, To>;

enum Unsigned { Zero, First };
enum Signed { Minus = -1, Plus };
enum Fixed : int { Some };
/* (its underlying type is unsigned; the type it promotes to is int) */
enum Positive { Single = 1, Many = 300 };
enum Large { Largest = 0x80000000u };
enum Byte : unsigned char { Small };
enum class Scoped { X };
struct Class {
    int member;
    void function();
};

static_assert(narrows<Unsigned, float> && narrows<Unsigned, double> &&
              narrows<Signed, long double> && narrows<Fixed, double> &&
              narrows<Byte, float>);
static_assert(narrows<Unsigned, bool> && narrows<Unsigned, char> &&
              narrows<Signed, unsigned> && narrows<Fixed, short> &&
              narrows<Byte, signed char>);
static_assert(fits<Unsigned, unsigned> && fits<Signed, int> &&
              fits<Fixed, long> && fits<Byte, short> &&
              fits<Byte, unsigned char>);
static_assert(narrows<Scoped, double> && narrows<Scoped, int>);
static_assert(narrows<int Class::*, bool> &&
              narrows<void (Class::*)(), bool> && narrows<int *, bool>);

static_assert(fits<Positive, int> && fits<Positive, unsigned> &&
              narrows<Positive, short> && narrows<Large, int> &&
              fits<Large, unsigned>);

/* a constant that converts back to its value does not */
constexpr Unsigned constant = First;
float exact{constant};
char small{First};
bool truth{First};
template <class T, Unsigned V> T given()
{
    return T{V};
}

int main()
{
    if (exact != 1 || small != 1 || !truth)
        return 1;
    return given<double, First>() == 1 ? 0 : 2;
}
