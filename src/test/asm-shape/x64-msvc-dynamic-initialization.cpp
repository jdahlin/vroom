/* [impl.clang], Microsoft's ABI: the destructor of a variable is run by a function that atexit is given, and a
 * thread's by one that __tlregdtor is.  A thread that was there before the
 * module initializes its variables when it first uses one that code
 * initializes, or another unit's __declspec(thread) one, which code may.  That
 * is a specifier of each variable it is written before; and a block's extern
 * declaration names the same thread_local variable.  One of an inline function has a bit of the guard ??__J
 * that cl's code shares: `constant` has none, `second` the second.
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fno-exceptions
 * MATCH: "??__Eshared@@YAXXZ": "\?\?__Fshared@@YAXXZ"(?:.*\n)*?[^\n]*\tatexit
 * MATCH: "??__Eeach@@YAXXZ": "\?\?__Feach@@YAXXZ"(?:.*\n)*?[^\n]*\t__tlregdtor
 * MATCH: "?read@@YAHXZ": __tls_guard@SECREL32(?:.*\n)*?[^\n]*__dyn_tls_on_demand_init(?:.*\n)*?[^\n]*"\?each@@3UD@@A"@SECREL32
 * MATCH: "?read_other@@YAHXZ": __dyn_tls_on_demand_init(?:.*\n)*?[^\n]*"\?other@@3HA"@SECREL32
 * MATCH: "?read_leading@@YAHXZ": __dyn_tls_on_demand_init(?:.*\n)*?[^\n]*"\?leading@@3HA"@SECREL32
 * MATCH: "?read_static@@YAHXZ": "\?count@\?1\?\?read_static@@YAHXZ@4HA"@SECREL32
 * MATCH: "?read_member@@YAHXZ": "\?member@S@@2HA"@SECREL32
 * MATCH: "?read_block@@YAHXZ": __dyn_tls_on_demand_init(?:.*\n)*?[^\n]*"\?elsewhere@@3HA"@SECREL32
 * MATCH: "?block@@YAHXZ": "\?\?__J\?1\?\?block@@YAHXZ@51"@SECREL32(?:.*\n)*?\t(?:testl|andl)\t\$2, 
 */
struct D {
    int x;
    D(int);
    ~D();
};
int make();
inline D shared(1);
thread_local D each(2);
int read()
{
    return each.x;
}
[[gnu::noinline]] inline int block()
{
    thread_local int constant = 5;
    thread_local int first = make();
    thread_local int second = make();
    return constant++ + first + second;
}
int call()
{
    return block();
}
extern __declspec(thread) int other;
int read_other()
{
    return other;
}
__declspec(thread) int leading = make();
int read_leading()
{
    return leading;
}
int read_static()
{
    __declspec(thread) static int count;
    return ++count;
}
struct S {
    __declspec(thread) static int member;
};
__declspec(thread) int S::member = 3;
int read_member()
{
    return S::member;
}
int read_block()
{
    extern thread_local int elsewhere;
    return elsewhere;
}
