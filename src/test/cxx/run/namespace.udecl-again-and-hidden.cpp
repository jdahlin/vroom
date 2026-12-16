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

int main()
{
    if (f(1) != 1 || f(1.0) != 2)
        return 1;
    delete new Derived;
    if (freed != 1)
        return 2;
    return 0;
}
