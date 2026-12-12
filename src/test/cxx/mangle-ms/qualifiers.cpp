int ordinary; extern const int cn = 1; volatile int vn; extern const volatile int cvn = 2;
extern int * const volatile epcv = nullptr;
void a(volatile int*) {} void b(const volatile int*) {}
void c(int * volatile *) {} void d(int * const volatile *) {}
// MSVC: ?ordinary@@3HA
// MSVC: ?cn@@3HB
// MSVC: ?vn@@3HC
// MSVC: ?cvn@@3HD
// MSVC: ?epcv@@3SEAHEA
// MSVC: ?a@@YAXPECH@Z
// MSVC: ?b@@YAXPEDH@Z
// MSVC: ?c@@YAXPECREAH@Z
// MSVC: ?d@@YAXPEDSEAH@Z
