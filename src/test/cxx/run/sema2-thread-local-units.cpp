//% skip when=os:emscripten why=calls __cxa_thread_atexit_impl, glibc's
/* cxx-run-requires: os!=windows */
/* cxx-run-units: sema2-thread-local-units-other.cpp */
// std: c++20
/* [basic.stc.thread]: another translation unit's thread_local variables, by
   their wrappers */
/* libstdc++'s, which the test run time has not */
#ifndef __APPLE__ /* (dyld registers them: _tlv_atexit) */
extern "C" int __cxa_thread_atexit_impl(void (*)(void *), void *, void *);
extern "C" int __cxa_thread_atexit(void (*destructor)(void *), void *object,
                                   void *handle)
{
    return __cxa_thread_atexit_impl(destructor, object, handle);
}
#endif

static int n;
int f()
{
    return ++n;
}
struct D {
    int v;
    D(int);
    ~D();
};
extern "C" int printf(const char *, ...);
D::D(int x) : v(x + 40)
{
}
D::~D()
{
    printf("~D %d\n", v);
}
int g = 9;
thread_local int plain = 5;
thread_local int dyn = f();
thread_local D obj(1);
thread_local int &ref = (f(), g);
constinit thread_local int ci = 4;
__thread int gt = 8;
struct M {
    static thread_local int m;
    static inline thread_local D im{6};
};
thread_local int M::m = f();
inline thread_local int inl = f();
void other();
int main()
{
    other();
    printf("%d %d %d\n", plain, inl, M::im.v);
    other();
}
