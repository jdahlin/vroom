/* cxx-run-flags: -std=c++20 -fsema2 */
// [expr.ref]/6.4: a nested type is no member an expression names, which a
// requirement finds false
extern "C" int printf(const char *, ...);
template <class T> T &&declval();
template <class C> using Element = typename decltype(declval<C>().span())::element_type;
template <class C> concept Has = requires { typename Element<C>; };
struct S { using element_type = int; };
struct Function { S span(); };
struct Class { struct span {}; };
struct Alias { using span = S; };
struct Enumeration { enum span {}; };
struct Enumerator { enum { span }; };
int main()
{
    printf("%d %d %d %d %d\n", Has<Function>, Has<Class>, Has<Alias>, Has<Enumeration>, Has<Enumerator>);
}
