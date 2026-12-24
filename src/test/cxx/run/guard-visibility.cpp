/* [abi:guards], [impl.clang]: a guard variable has its variable's visibility.
   Shared with another module's while the variable is not, it keeps this
   module's variable from its initialization */
extern "C" int printf(const char *, ...);

int made = 0;
int make() { return ++made; }

#pragma GCC visibility push(hidden)
inline int &hidden_local()
{
    static int value = make();
    return value;
}
template <class T> struct HiddenFamily {
    static T value;
};
template <class T> T HiddenFamily<T>::value = make();
inline int hidden_inline = make();
template <class T> int &hidden_local_of_template()
{
    static int value = make();
    static int constant = 7;
    return constant += value - value;
}
#pragma GCC visibility pop

__attribute__((visibility("hidden"))) inline int &hidden_by_attribute()
{
    static int value = make();
    return value;
}
template <class T> struct Attributed {
    __attribute__((visibility("hidden"))) static T value;
};
template <class T> T Attributed<T>::value = make();
inline int &visible_local()
{
    static int value = make();
    return value;
}
template <class T> struct VisibleFamily {
    static T value;
};
template <class T> T VisibleFamily<T>::value = make();

int main()
{
    int sum = HiddenFamily<int>::value + hidden_inline + Attributed<int>::value +
              VisibleFamily<int>::value;
    printf("%d %d\n", sum, made);
    printf("%d %d %d %d\n", hidden_local(), hidden_local_of_template<int>(),
           hidden_by_attribute(), visible_local());
    return 0;
}
