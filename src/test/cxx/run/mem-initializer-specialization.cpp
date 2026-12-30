/* [class.base.init]/3: a mem-initializer naming a class that a dependent base
   may be is judged in the instantiation */
// std: c++20
template <int N> struct B {
    int n = N;
};
template <int N> struct F : B<N> {
    typedef B<1> base;
    F() : base()
    {
    }
};
int main()
{
    return F<1>().n - 1;
}
