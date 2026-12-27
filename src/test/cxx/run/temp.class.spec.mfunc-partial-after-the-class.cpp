/* [temp.class.spec.mfunc]/2: a class template's specialization has the partial
   specializations of its member templates that were declared when it was
   instantiated: one defined later is not in it */
/* cxx-run-flags: -std=c++20 */
template <class> struct Box {
};
template <class T> struct Outer {
    template <class U> static constexpr int value = 0;
    template <class U> struct Member {
        static constexpr int value = 0;
    };
    template <template <class> class Of, class U>
    static constexpr int nested = 0;
};
int before = sizeof(Outer<int>);
template <class T>
template <class U>
constexpr int Outer<T>::value<U *> = 1;
template <class T> template <class U> struct Outer<T>::Member<U *> {
    static constexpr int value = 1;
};
template <class T>
template <template <class> class Of, class U>
constexpr int Outer<T>::nested<Of, U *> = 1;
int main()
{
    if (Outer<int>::value<int *> || Outer<int>::Member<int *>::value ||
        Outer<int>::nested<Box, int *>)
        return 1;
    if (!Outer<char>::value<int *> || !Outer<char>::Member<int *>::value ||
        !Outer<char>::nested<Box, int *>)
        return 2;
    return 0;
}
