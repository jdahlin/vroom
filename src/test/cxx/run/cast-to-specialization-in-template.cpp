/* [expr.static.cast]/11: a cast between a specialization and the current
   instantiation is judged in the instantiation */
// std: c++20
template <class T> struct B;
template <class T> struct D;
template <class T> struct B {
    int get();
    int k = 3;
};
template <class T> struct D : B<T> {
    int get()
    {
        return 4;
    }
};
template <class T> int B<T>::get()
{
    return static_cast<D<int> *>(this)->get();
}
int main()
{
    D<int> d;
    return static_cast<B<int> &>(d).get() - 4;
}
