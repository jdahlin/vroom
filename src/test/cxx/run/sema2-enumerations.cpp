/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [dcl.enum] enumerations at run time: enumerators as constants,
   parameters and variables of enumeration type (mangled as their names),
   their integral promotion ([conv.prom]/3, /4), comparisons of a scoped
   enumeration ([expr.arith.conv]/1.1), the casts of [expr.static.cast]/9,
   /10 and qualified names of enumerators ([basic.lookup.qual]); the exit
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
int main()
{
    return run(green, Size::small, 300);
}
