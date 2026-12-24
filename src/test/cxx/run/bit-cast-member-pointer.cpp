/* cxx-run-flags: -std=c++20 */
// [bit.cast]/1: pointers to members and std::nullptr_t are trivially copyable
// scalar types; a pointer to member function has two words.
struct S {
    int a, b;
    int f(int x) { return x + b; }
};
struct Two {
    long long first, second;
};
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
    if ((s.*cast<Function>(cast<Two>(&S::f)))(5) != 7)
        return 1;
    if ((s.*cast<Function>(cast<__int128>(&S::f)))(5) != 7)
        return 2;
    if (cast<long long>(&S::b) != sizeof(int))
        return 3;
    if (s.*cast<Data>(static_cast<long long>(sizeof(int))) != 2)
        return 4;
    return cast<void *>(nullptr) != nullptr;
}
