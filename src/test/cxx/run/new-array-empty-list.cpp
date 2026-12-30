/* [dcl.init.aggr]/5: each element of new T[n]{} is copy-initialized from an
   empty initializer list */
// std: c++20
namespace std
{
using size_t = decltype(sizeof 0);
template <class E> class initializer_list
{
    const E *b;
    size_t n;

  public:
    size_t size() const
    {
        return n;
    }
};
} // namespace std
struct A {
    long n;
    A(std::initializer_list<int> l) : n(l.size() + 3)
    {
    }
};
struct D {
    int n;
    D(int i = 7) : n(i)
    {
    }
};
struct P {
    int a = 4, b;
};
int main()
{
    int n = 2;
    A *a = new A[2]{};
    A *v = new A[n]{};
    D *d = new D[2]{};
    P *p = new P[n]{};
    return a[1].n + v[1].n + d[1].n + p[1].a + p[1].b - 17;
}
