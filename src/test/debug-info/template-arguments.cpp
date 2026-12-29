/* DWARF5 2.23, 5.7.7: a class's name with every template argument and scope, as clang writes it,
   its template arguments, member typedefs and static data members, and the character types that are
   types of their own: what a debugger's printers of a library's classes read */
/* PRINT N B Ch c32 c16 wide letter s.word v2 */
/* WHATIS N c32 c16 wide letter s nested v v2 h */
namespace lib { inline namespace v1 {
template <class T> struct traits {};
template <class C, class Tr = traits<C>> struct text {
    typedef C value_type;
    static const int word = 8 * sizeof(C);
    C *p;
};
template <int N, bool B, char Ch, auto X, class... Ts> struct values {
    int a;
    int stop()
    {
        return a; /* STOP */
    }
};
template <template <class> class Of> struct holds { int b; };
} }
enum E { e1 };
int object;
char32_t c32 = U'a';
char16_t c16 = u'a';
wchar_t wide = L'a';
bool letter = true;
lib::text<char> s;
lib::text<lib::text<char>> nested;
lib::values<3, true, 'x', e1, int, lib::text<char>> v;
lib::values<-1, false, '\n', &object> v2;
lib::holds<lib::traits> h;
int main()
{
    return v.stop();
}
