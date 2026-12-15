/* [expr.dynamic.cast]/7, /8: dynamic_cast of pointers, to void * and to a
   class, null kept */
/* cxx-run-vflags: -fvir-cxx=only */
/* cxx-run-flags: -frtti */
/* no C++ library in these tests: A and C start the complete object */
extern "C" {
extern const void *const _ZTVN10__cxxabiv117__class_type_infoE[4] = {};
extern const void *const _ZTVN10__cxxabiv121__vmi_class_type_infoE[4] = {};
void *__dynamic_cast(const void *sub, const void *src, const void *dst, __PTRDIFF_TYPE__)
{
    __PTRDIFF_TYPE__ top = (*static_cast<const __PTRDIFF_TYPE__ *const *>(sub))[-2];
    if (!src || !dst || !top)
        return nullptr;
    return const_cast<char *>(static_cast<const char *>(sub)) + top;
}
}

struct A {
    virtual void a()
    {
    }
    int x = 1;
};
struct B {
    virtual void b()
    {
    }
    int y = 2;
};
struct C : A, B {
};

__attribute__((noinline)) void *whole(B *p)
{
    return dynamic_cast<void *>(p);
}
__attribute__((noinline)) A *across(B *p)
{
    return dynamic_cast<A *>(p);
}
__attribute__((noinline)) C *down(B *p)
{
    return dynamic_cast<C *>(p);
}

int main()
{
    C c;
    B plain;
    B *p = &c;
    if (whole(p) != static_cast<void *>(&c) || whole(nullptr))
        return 1;
    if (across(p) != static_cast<A *>(&c) || across(&plain) || across(nullptr))
        return 2;
    if (down(p) != &c || down(&plain) || down(nullptr))
        return 3;
    return 0;
}
