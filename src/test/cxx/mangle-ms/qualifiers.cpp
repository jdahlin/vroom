int ordinary; extern const int cn = 1; volatile int vn; extern const volatile int cvn = 2;
extern int * const volatile epcv = nullptr;
void a(volatile int*) {} void b(const volatile int*) {}
void c(int * volatile *) {} void d(int * const volatile *) {}
// MANGLE: ?ordinary@@3HA
// MANGLE: ?cn@@3HB
// MANGLE: ?vn@@3HC
// MANGLE: ?cvn@@3HD
// MANGLE: ?epcv@@3SEAHEA
// MANGLE: ?a@@YAXPECH@Z
// MANGLE: ?b@@YAXPEDH@Z
// MANGLE: ?c@@YAXPECREAH@Z
// MANGLE: ?d@@YAXPEDSEAH@Z
