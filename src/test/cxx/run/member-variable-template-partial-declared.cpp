/* [temp.class.spec]/1, [temp.mem]/1: a partial specialization of a member
   variable template declared in the class without an initializer and
   defined outside it */
struct A {
    template <class T, class U> static const T r;
    template <class T> static const T r<T, int>;
};
template <class T, class U> const T A::r = T(100);
template <class T> const T A::r<T, int> = T(5);

int main()
{
    if (A::r<int, char> != 100)
        return 1;
    if (A::r<int, int> != 5)
        return 2;
    return 0;
}
