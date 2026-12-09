// The functions around dynamic and thread-local initialization are built
// straight to VIR ([basic.start.dynamic], [basic.stc.thread]); __tls_init
// and __cxx_global_var_init too, which -O2 inlines.
// PREBUILT: __cxx_global_array_dtor
// PREBUILT: _ZTW5local
// PREBUILT: _ZTH5local
// PREBUILT: _ZTW5other
// PREBUILT: _GLOBAL__sub_I_initialization.cpp
int make();
int global = make();
thread_local int local = make();
extern thread_local int other;

int read() { return local + other; }

struct Counted {
    Counted();
    ~Counted();
};
Counted counted[3];
int &bound = global;
