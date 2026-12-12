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

// MSVC: ?ret@@YAPEAHXZ
// MSVC: ?ref@@YAAEAHAEAH@Z
// MSVC: ?ptrptr@@YAXPEAPEAH@Z
// MSVC: ?cvptr@@YAXPEBQEAH@Z
// MSVC: ?refs@@YAXAEAPEAHAEAPEBH@Z
// MSVC: ?p@@3PEAHEA
// MSVC: ?q@@3PEBHEB
// MSVC: ?pc@@3QEAHEA
// MSVC: ?pp@@3PEAPEAHEA
// MSVC: ?pv@@3REAHEA
// MSVC: ?pointee@@3PEDHED
