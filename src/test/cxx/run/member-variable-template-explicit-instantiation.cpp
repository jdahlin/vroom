/* [temp.explicit]/3: a member variable template's specialization
   explicitly instantiated through its class; [temp.mem]/1: its definition
   outside the class with or without an initializer */
struct A {
    template <class T> static T zero;
    template <class T> static T hundred;
    template <class T, class U> static const T r = T(100);
    template <class T> static const T r<T, int> = T(5);
};
template <class T> T A::zero;
template <class T> T A::hundred = T(100);
template <class T, class U> const T A::r;
template <class T> const T A::r<T, int>;

template int A::zero<int>;
template long A::hundred<long>;
template const int A::r<int, char>;
template const int A::r<int, int>;

int main()
{
    if (A::zero<int> != 0 || A::hundred<long> != 100)
        return 1;
    if (A::r<int, char> != 100 || A::r<int, int> != 5)
        return 2;
    return 0;
}
