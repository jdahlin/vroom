/* cxx-run-flags: -std=c++20 */
/* [dcl.ambig.res]/1, [basic.lookup.unqual]/13: what a static data member's definition has in its parentheses is looked
   up in the class: an enumerator makes an initializer, a type parameters */
class Key
{
    enum { Unicode = 0x100 };
    typedef int Integer;
    static constexpr int M = 3;

  public:
    int v;
    constexpr Key(int x) : v(x) {}
    static const Key Tab, Escape, Space, Times;
    static Key made(Integer);
};
inline constexpr Key Key::Tab(Unicode | (9));
inline constexpr Key Key::Escape(Unicode | (0x001B));
inline constexpr Key Key::Space(Unicode);
inline constexpr Key Key::Times(M * (2));
Key Key::made(Integer)
{
    return 1;
}
namespace names
{
enum { Named = 6 };
extern int v;
}
int names::v(Named);
int main()
{
    return Key::Tab.v != 0x109 || Key::Escape.v != 0x11b || Key::Space.v != 0x100 || Key::Times.v != 6 ||
           names::v != 6 || Key::made(0).v != 1;
}
