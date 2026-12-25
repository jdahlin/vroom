int *ret() { return nullptr; }
int &ref(int &x) { return x; }
void ptrptr(int **) {}
void cvptr(int * const *) {}
void refs(int *&, const int *&) {}
int *p;
const int *q;
extern int * const pc = nullptr;
int **pp;
int * volatile pv;
const volatile int *pointee;

// MANGLE: ?ret@@YAPEAHXZ
// MANGLE: ?ref@@YAAEAHAEAH@Z
// MANGLE: ?ptrptr@@YAXPEAPEAH@Z
// MANGLE: ?cvptr@@YAXPEBQEAH@Z
// MANGLE: ?refs@@YAXAEAPEAHAEAPEBH@Z
// MANGLE: ?p@@3PEAHEA
// MANGLE: ?q@@3PEBHEB
// MANGLE: ?pc@@3QEAHEA
// MANGLE: ?pp@@3PEAPEAHEA
// MANGLE: ?pv@@3REAHEA
// MANGLE: ?pointee@@3PEDHED
