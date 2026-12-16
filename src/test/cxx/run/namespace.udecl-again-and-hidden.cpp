/* Declarations found through others: a using-declaration repeated in the
   global namespace ([namespace.udecl]/10), allocation functions a
   using-declaration makes public (/19), a block's declaration beside a
   function with enable_if ([basic.link]/6) */
using size = decltype(sizeof 0);
extern "C" void *malloc(size);
extern "C" void free(void *);

int f(int)
{
    return 1;
}
namespace N
{
int f(double)
{
    return 2;
}
} // namespace N
using N::f;
using N::f;
using N::f;

int freed;
struct Base {
  protected:
    void *operator new(size n)
    {
        return malloc(n);
    }
    void operator delete(void *p)
    {
        freed++;
        free(p);
    }
};
struct Derived : Base {
    using Base::operator new;
    using Base::operator delete;
};

int limited(int) __attribute__((enable_if(true, "enabled")));
void limited(int);
void declares()
{
    void limited(int);
}
void plain(int);
__attribute__((enable_if(true, "enabled"))) int plain(int);
void declares_limited()
{
    int plain(int) __attribute__((enable_if(true, "enabled")));
}

/* [dcl.meaning]/1: a member of an element of N2's inline namespace set */
namespace J
{
int g(int);
}
namespace N2
{
inline namespace I
{
template <class T> void g(T);
int g(int);
int calls_g()
{
    return g(1);
}
} // namespace I
using J::g;
using I::g;
} // namespace N2
int N2::g(int)
{
    return 3;
}

int main()
{
    if (f(1) != 1 || f(1.0) != 2)
        return 1;
    delete new Derived;
    if (freed != 1)
        return 2;
    if (N2::calls_g() != 3)
        return 3;
    return 0;
}
