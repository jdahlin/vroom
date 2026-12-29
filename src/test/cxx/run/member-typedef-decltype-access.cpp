/* [class.access]/4: the decltype of a member typedef-name names what its
   class may, whatever class names the typedef */
// std: c++20
template <class T> class F
{
    class G
    {
        template <class U> static T *test(...)
        {
            return nullptr;
        }
        typedef int D;

      public:
        typedef decltype(test<D>(0)) type;
    };

  public:
    T get(T *p)
    {
        typename G::type a = p;
        return *a;
    }
    typedef typename G::type pointer;
};
int main()
{
    int i = 6;
    F<int> f;
    F<int>::pointer p = &i;
    return f.get(p) - 6;
}
