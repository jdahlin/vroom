/* [ext:microsoft_declspec] dllimport: a variable or function of a DLL is reached through the import table's
 * __imp_ pointer, an inline function too, which gets no body here; its address is no constant in C++, so code
 * initializes what holds one.  A template argument names it all the same, and a later declaration without
 * dllimport makes the entity this program's.
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O1
 * FLAGS: -std=c++20 -Wno-inconsistent-dllimport
 * MATCH: "?read@@YAHXZ": \tmovq\t"?__imp_c_value"?\(%rip\), %r\w+\n
 * MATCH: "?read@@YAHXZ": \tmovq\t"__imp_\?constant@@3HB"\(%rip\), %r\w+\n
 * MATCH: "?read@@YAHXZ": \tmovq\t"__imp_\?member@S@@2HA"\(%rip\), %r\w+\n
 * MATCH: "?calls@@YAXAEAUS@@@Z": \tcallq\t\*"__imp_\?function@@YAXXZ"\(%rip\)\n
 * MATCH: "?calls@@YAXAEAUS@@@Z": \tcallq\t\*"__imp_\?method@S@@QEAAXXZ"\(%rip\)\n
 * MATCH: "?calls@@YAXAEAUS@@@Z": \tcallq\t"\?own@@YAXXZ"\n
 * MATCH: "?inlined@@YAHXZ": "__imp_\?counter@@YAHXZ"\(%rip\)
 * MATCH: "?same@@YA_NP6AXXZ@Z": "__imp_\?function@@YAXXZ"\(%rip\)
 * MATCH: "??__Epointer@@YAXXZ": \tmovq\t"?__imp_c_value"?\(%rip\), %r\w+\n
 * MATCH: "??__Eaddress@@YAXXZ": \tmovq\t"__imp_\?function@@YAXXZ"\(%rip\), %r\w+\n
 * MATCH: "?templates@@YAHXZ": "__imp_\?\?\$variable@H@@3HA"\(%rip\)
 * MATCH: "?templates@@YAHXZ": "__imp_\?\?\$generic@H@@YAHH@Z"\(%rip\)
 * MATCH: "?templates@@YAHXZ": \tcallq\t"\?\?\$generic@D@@YAHD@Z"\n
 * MATCH: "?templates@@YAHXZ": "__imp_\?\?\$elsewhere@H@@YAHH@Z"\(%rip\)
 * MATCH: "?templates@@YAHXZ": "__imp_\?get@\?\$Holder@H@@SAHXZ"\(%rip\)
 * MATCH: "?attribute@@YAHXZ": "__imp_\?gnu_value@@3HA"\(%rip\)
 * MATCH: "??__Emember_pointer@@YAXXZ": \tmovq\t"__imp_\?method@S@@QEAAXXZ"\(%rip\), %r\w+\n
 */
extern "C" __declspec(dllimport) int c_value;
extern __declspec(dllimport) const int constant;
__declspec(dllimport) void function();
__declspec(dllimport) void own();
void own();
__declspec(dllimport) inline int counter()
{
    static int n;
    return ++n;
}
struct S {
    __declspec(dllimport) static int member;
    __declspec(dllimport) void method();
};

int read()
{
    return c_value + constant + S::member;
}
void calls(S &s)
{
    function();
    s.method();
    own();
}
int inlined()
{
    return counter();
}
bool same(void (*f)())
{
    return f == function;
}
int *pointer = &c_value;
void (*address)() = &function;
template <int *> struct Named {
};
Named<&c_value> named;

template <class T> __declspec(dllimport) int variable;
template <class T> __declspec(dllimport) int generic(T);
template <> int generic(char);
template <class T> int elsewhere(T)
{
    return 1;
}
extern template __declspec(dllimport) int elsewhere(int);
template <class T> struct Holder {
    __declspec(dllimport) static int get();
};
int templates()
{
    return variable<int> + generic(1) + generic('a') + elsewhere(1) +
           Holder<int>::get();
}
[[gnu::dllimport]] extern int gnu_value;
int attribute()
{
    return gnu_value;
}
void (S::*member_pointer)() = &S::method;
