/* the variables sema2-thread-local-units.cpp defines, named */
int f();
struct D {
    int v;
    D(int);
    ~D();
};
extern thread_local int plain;
extern thread_local int dyn;
extern thread_local D obj;
extern thread_local int &ref;
extern constinit thread_local int ci;
extern __thread int gt;
extern inline thread_local int inl;
struct M {
    static thread_local int m;
    static inline thread_local D im{6};
};
inline thread_local int inl = f();
extern "C" int printf(const char *, ...);
void other()
{
    printf("%d %d %d %d %d %d %d %d %d\n", plain, dyn, obj.v, ref, ci, gt, inl,
           M::m, M::im.v);
    plain++;
    inl++;
    M::im.v++;
}
