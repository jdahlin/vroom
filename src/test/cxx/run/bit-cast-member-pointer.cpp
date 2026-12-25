/* cxx-run-flags: -std=c++20 -fno-sema2 */
// [bit.cast]/1: pointers to members and std::nullptr_t are trivially copyable
// scalar types; a pointer to member function has two words in the Itanium
// ABI, one in Microsoft's, whose pointer to data member is an int.
struct S {
    int a, b;
    int f(int x) { return x + b; }
};
#ifdef _MSC_VER
struct Words {
    long long first;
};
using FunctionInteger = long long;
using DataInteger = int;
#else
struct Words {
    long long first, second;
};
using FunctionInteger = __int128;
using DataInteger = long long;
#endif
using Function = int (S::*)(int);
using Data = int S::*;
template <class To, class From>
[[gnu::noinline]] To cast(From from)
{
    return __builtin_bit_cast(To, from);
}

int main()
{
    S s{1, 2};
    if ((s.*cast<Function>(cast<Words>(&S::f)))(5) != 7)
        return 1;
    if ((s.*cast<Function>(cast<FunctionInteger>(&S::f)))(5) != 7)
        return 2;
    if (cast<DataInteger>(&S::b) != sizeof(int))
        return 3;
    if (s.*cast<Data>(static_cast<DataInteger>(sizeof(int))) != 2)
        return 4;
    return cast<void *>(nullptr) != nullptr;
}
