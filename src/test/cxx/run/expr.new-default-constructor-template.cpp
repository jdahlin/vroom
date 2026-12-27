/* [dcl.init]/7: new T and new T[n] without an initializer call T's default
   constructor, also when T declares constructor templates alone: it was not
   called, and the members' default member initializers were not used. */
int made = 0;
struct Plain {
    int one = 1;
    template <class T = int> Plain(T = 0)
    {
        made++;
    }
};
struct Pack {
    int two;
    template <class... T> Pack(T...) : two(2 + sizeof...(T))
    {
        made++;
    }
};
template <class U> struct Of {
    U three = 3;
    template <class T = U> Of()
    {
        made++;
    }
    ~Of()
    {
        made--;
    }
};
template <class T> int read(T *one, int T::*member)
{
    int value = one->*member;
    delete one;
    return value;
}
template <class T> int read_last(T *all, int n, int T::*member)
{
    int value = all[n - 1].*member;
    delete[] all;
    return value;
}
int main()
{
    int n = 3;
    if (read(new Plain, &Plain::one) != 1 || made != 1)
        return 1;
    if (read_last(new Plain[2], 2, &Plain::one) != 1 || made != 3)
        return 2;
    if (read(new Pack, &Pack::two) != 2 || made != 4)
        return 3;
    if (read_last(new Pack[n], n, &Pack::two) != 2 || made != 7)
        return 4;
    if (read(new Of<int>, &Of<int>::three) != 3 || made != 7)
        return 5;
    if (read_last(new Of<int>[n], n, &Of<int>::three) != 3 || made != 7)
        return 6;
    return 0;
}
