/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [dcl.stc]/1, [ext:gnu_thread_local], [ext:clang_c11_thread_local]: where
   thread_local, __thread and _Thread_local are not allowed, and what the last
   two ask of the variable */
thread_local thread_local int a;
__thread thread_local int b;
__thread static int c;
int f();
__thread int d = f();
struct D {
    ~D();
};
struct C {
    int x;
    constexpr C() : x(1)
    {
    }
};
struct N {
    N();
};
__thread D e;
__thread C g;
__thread N h;
void k()
{
    __thread int l;
    _Thread_local int m;
    static __thread int n = f();
}
extern __thread int o;
thread_local int o = 1;
extern __thread int p;
thread_local int p = f();
extern thread_local int q;
__thread int q = 1;
struct S {
    thread_local int m;
    __thread int n;
    thread_local void g();
    static __thread int z;
    static thread_local int y;
};
__thread int S::z = 3;
int S::y;
template <class T> thread_local void tf();
__thread void fn();
void prm(thread_local int x);
