/* [basic.link]/11: the block-scope extern declarations of dependent types
   are compared with the earlier ones in each instantiation, which names the
   entity they redeclare */
// std: c++20
int a = 5;
int arr[1] = {4};
int Maker()
{
    return 6;
}
template <class F> int called(F f)
{
    return f();
}
template <class T> int variables()
{
    extern T a;
    extern int arr[1];
    extern int arr[sizeof(T) / sizeof(T)];
    return a + arr[0];
}
template <class T> int functions()
{
    extern T Maker(void);
    T (*p)(void) = Maker;
    T (*q)(void) = &Maker;
    return called(Maker) + p() + q() + Maker();
}
int main()
{
    if (variables<int>() != 9)
        return 1;
    return functions<int>() != 24;
}
