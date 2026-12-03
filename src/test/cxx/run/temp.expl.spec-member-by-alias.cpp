// [temp.expl.spec]/1: an explicit specialization of a static data member
// names the class specialization through an alias (LLVM's EarlyCSE.cpp).
template <bool B> struct Pass {
    static char ID;
    static int count;
};
template <bool B> char Pass<B>::ID = 1;
template <bool B> int Pass<B>::count = 5;

using Plain = Pass<false>;
typedef Pass<true> Fancy;

template <> char Plain::ID = 0;
template <> int Fancy::count = 9;

int main()
{
    if (Plain::ID != 0 || Pass<true>::ID != 1)
        return 1;
    if (Pass<false>::count != 5 || Fancy::count != 9)
        return 2;
    return 0;
}
