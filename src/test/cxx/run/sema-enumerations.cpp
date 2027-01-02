/* cxx-run-flags: -std=c++20 */
/* sema: [dcl.enum] enumerations at run time: enumerators as constants,
   parameters and variables of enumeration type (mangled as their names),
   their integral promotion ([conv.prom]/3, /4), comparisons of a scoped
   enumeration ([expr.arith.conv]/1.1), the casts of [expr.static.cast]/9,
   /10, qualified names of enumerators ([basic.lookup.qual]) and the
   enumerators a using-enum-declaration brings into a namespace, a class
   and a block ([enum.udecl]/2), an unnamed enumeration's typedef-name for
   linkage ([dcl.typedef]/9), a cast to a bool-based enumeration
   ([conv.bool]), the type traits of enumerations and a qualifier a local
   variable does not hide ([basic.lookup.qual]/1); the exit
   status counts the results that differ from the standard's (0). */
enum Colour { red, green = 5, blue };
enum class Size : short { small = -2, large = 300 };
enum Wide : unsigned long long { top = 0xffffffffffffffffull };
struct Holder {
    enum Inner { first = 7, second };
};
namespace space {
enum Kind { a = 11, b };
}
enum class Fruit { orange = 3, apple };
namespace brought {
using enum Fruit;
}
struct Basket {
    using enum Fruit;
};
using Alias = Size;
typedef enum { none, some } Unnamed;
enum class Flag : bool { off = false, on = true };
enum Plain { plain };
/* [basic.scope.pdecl]/3: an initializer names the enumerator before it;
   [dcl.enum]/5: the increment past int's range is of a wider type */
enum Chained { c1 = 4, c2 = c1 * 2, c3 };
#ifdef _MSC_VER /* (an int whatever its enumerators are, in Microsoft's ABI) */
enum Boundary : unsigned { below = 0x7fffffff, above };
#else
enum Boundary { below = 0x7fffffff, above };
#endif
int linked(Unnamed u)
{
    return u;
}
Flag flag(int i)
{
    return static_cast<Flag>(i);
}
int differs(long long got, long long want)
{
    return got != want;
}
int promoted(Colour c, int k)
{
    return c + k;
}
bool same(Size x, Size y)
{
    return x == y;
}
Size from(int i)
{
    return static_cast<Size>(i);
}
int run(Colour c, Size s, int i)
{
    Colour local = blue;
    Size other = Size::large;
    return differs(promoted(c, 1), 6) + differs(local, 6) +
           differs(static_cast<int>(s), -2) + differs(same(s, other), 0) +
           differs(same(from(i), other), 1) +
           differs(static_cast<short>(from(i + 65536)), 300) +
           differs(static_cast<int>(Holder::second) + space::b, 20) +
           differs(Holder::Inner::first, 7) + differs(-c, -5) +
           differs(~c, -6) + differs(!c, 0) +
           differs(static_cast<unsigned long long>(top) == ~0ull, 1);
}
int used()
{
    using enum Alias;
    return differs(static_cast<int>(brought::apple), 4) +
           differs(static_cast<int>(Basket::orange), 3) +
           differs(static_cast<int>(large), 300);
}
int checked()
{
    int Fruit = 0;
    return differs(linked(some), 1) + differs(flag(2) == Flag::on, 1) +
           differs(flag(256) == Flag::on, 1) + differs(flag(0) == Flag::off, 1) +
           differs(static_cast<Flag>(2) == Flag::on, 1) +
           differs(static_cast<int>(Fruit::apple), 4) + Fruit;
}
typedef Holder HolderAlias;
int ordered()
{
    return differs(c2, 8) + differs(c3, 9) +
           differs(above, 0x80000000ll) +
           differs(-above < 0, 0) + differs(::space::b, 12) +
           differs(HolderAlias::second, 8) +
           differs(static_cast<int>(::Alias::large), 300);
}
int traits()
{
    return differs(__is_enum(Flag) + 2 * __is_scoped_enum(Flag) +
                       4 * __is_compound(Flag) + 8 * __is_fundamental(Flag),
                   7) +
           differs(__is_enum(const Plain) + 2 * __is_scoped_enum(Plain) +
                       4 * __is_compound(volatile Plain) +
                       8 * __is_fundamental(Plain),
                   5);
}
int main()
{
    return run(green, Size::small, 300) + used() + checked() + traits() +
           ordered();
}
