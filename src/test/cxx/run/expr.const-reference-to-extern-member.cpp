// [expr.const]/13, [dcl.ref]: a constexpr reference bound to an element of an
// extern (not constexpr) object, its address taken in a constant initializer
// (LLVM's AArch64::FPR128RegClass, a reference into
// AArch64MCRegisterClassStorage.Classes, in a table of &RC).
struct RC {
    int a;
};
template <unsigned N> struct Storage {
    RC Classes[N];
    char Extra[4];
};
extern const Storage<80> St;
static constexpr const RC &R5 = St.Classes[5];
static constexpr const RC &R6 = St.Classes[6];
struct Info {
    unsigned Orig;
    const RC *C;
};
constexpr Info T[] = {
    {1, &R5},
    {2, &R6},
};
static_assert(T[1].Orig == 2);

const Storage<80> St = {};

int main()
{
    if (T[0].C != &St.Classes[5])
        return 1;
    if (T[1].C != &St.Classes[6])
        return 2;
    return 0;
}
