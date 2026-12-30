/* [over.match.class.deduct]/1: the guide of a constructor names what the
   class may name: a dependent base's protected member, a friend's private
   one */
// std: c++20
template <class T> struct Base {
  protected:
    using type = T;
};
template <class T> struct Cont : Base<T> {
    using argument = typename Base<T>::type;
    int n;
    Cont(T a, argument b) : n(a + b)
    {
    }
};
template <class> struct Friend;
template <class T> class Holder
{
    using type = T;
    friend Friend<T>;
};
template <class T> struct Friend {
    using argument = typename Holder<T>::type;
    int n;
    Friend(T a, argument b) : n(a - b)
    {
    }
};
int main()
{
    Cont c(1, 2);
    Friend f(3, 1);
    return c.n + f.n - 5;
}
