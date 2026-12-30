/* [class.access]/1: a private member of A<int> named in a member of A<T> is
   accessible in A<int>, which each instantiation checks */
// std: c++20
template <class T> struct A {
    int f()
    {
        constexpr A<int> a;
        return a.g();
    }

  private:
    constexpr int g() const
    {
        return 4;
    }
};
int main()
{
    A<int> a;
    return a.f() - 4;
}
