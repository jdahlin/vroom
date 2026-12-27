// A volatile bit-field is one access of clang's unit (sema2's lowering, bit-field-units.cpp).
// Why: `int a : 24` was stored by a two-byte and a one-byte store, and a field in the middle of a
// word read by an unaligned load of two bytes: a device register sees other accesses than clang's.
// ROW: none
// LEVEL: -O1
// TARGETS: x64
// COUNT: put24: load\.4.*volatile: 1
// COUNT: put24: store\.4.*volatile: 1
// COUNT: put24: (load|store)\.(1|2): 0
// COUNT: get_last: load\.4.*volatile: 1
// COUNT: get_last: load\.(1|2): 0
// COUNT: plain24: (load|store)\.(1|2): 0
// COUNT: beside: load\.(1|2): 0
// COUNT: beside: store\.2: 1
// COUNT: beside: store\.1: 1
struct Wide { int a : 24; };
struct Three { int a : 3; int b : 10; int c : 7; };
struct Beside { unsigned char x; int a : 24; };
extern "C" void put24(volatile Wide *p, int v) { p->a = v; }
extern "C" int get_last(volatile Three *p) { return p->c; }
extern "C" void plain24(Wide *p, int v) { p->a = v; }
extern "C" void beside(Beside *p, int v) { p->a = v; }
