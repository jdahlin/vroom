// What initializes a variable, ??__E, and what runs its destructor, ??__F ([msvc.initializer]).
struct D { int x; D(int); ~D(); };
int f();
D global(1);
static D internal(2);
extern "C" D c_linkage;
D c_linkage(3);
inline D shared(4);
namespace N { D in_namespace(5); struct C { static D member; static inline thread_local D each{6}; }; D C::member(7); }
template <class T> struct S { static T value; };
template <class T> T S<T>::value(8);
template <class T> int variable = f();
thread_local D each(9);
inline int block() { thread_local D here(1); { thread_local int inner = f(); static D once(2); return here.x + inner + once.x; } }
inline int inner_first() { { thread_local int a = f(); if (a) return a; } thread_local int b = f(); return b; }
int use() { return S<D>::value.x + variable<int> + block() + inner_first(); }
// MANGLE: ??__E?$variable@H@@YAXXZ
// MANGLE: ??__E?each@C@N@@2UD@@A@@YAXXZ
// MANGLE: ??__E?member@C@N@@2UD@@A@@YAXXZ
// MANGLE: ??__E?value@?$S@UD@@@@2UD@@A@@YAXXZ
// MANGLE: ??__Ec_linkage@@YAXXZ
// MANGLE: ??__Eeach@@YAXXZ
// MANGLE: ??__Eglobal@@YAXXZ
// MANGLE: ??__Ein_namespace@N@@YAXXZ
// MANGLE: ??__Einternal@@YAXXZ
// MANGLE: ??__Eshared@@YAXXZ
// MANGLE: ??__F?each@C@N@@2UD@@A@@YAXXZ
// MANGLE: ??__F?member@C@N@@2UD@@A@@YAXXZ
// MANGLE: ??__F?value@?$S@UD@@@@2UD@@A@@YAXXZ
// MANGLE: ??__Fc_linkage@@YAXXZ
// MANGLE: ??__Feach@@YAXXZ
// MANGLE: ??__Fglobal@@YAXXZ
// MANGLE: ??__Fhere@?1??block@@YAHXZ@YAXXZ
// MANGLE: ??__Fin_namespace@N@@YAXXZ
// MANGLE: ??__Finternal@@YAXXZ
// MANGLE: ??__Fonce@?2??block@@YAHXZ@YAXXZ
// MANGLE: ??__Fshared@@YAXXZ
// MANGLE: ??__J?1??block@@YAHXZ@51
// MANGLE: ??__J?2??inner_first@@YAHXZ@52
