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
