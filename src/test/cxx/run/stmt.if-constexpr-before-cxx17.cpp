/* [ext:clang_later_edition_features] C++17's if constexpr, fold-expressions
   and init-statements of if and switch in C++14, as clang accepts them
   (libc++'s headers use them in every mode) */
/* cxx-run-flags: -std=gnu++14 -w */
template <class... A> int sum(A... a) { return (a + ... + 0); }
template <class... A> bool all(A... a) { return (... && a); }
template <class T> int kind(T)
{
    if constexpr (sizeof(T) == 1)
        return 1;
    else
        return 8;
}
int pick(int v)
{
    if (int x = v * 2; x > 4)
        return x;
    switch (int y = v + 1; y) {
    case 2:
        return 20;
    default:
        return y;
    }
}
int main()
{
    if (sum(1, 2, 3) != 6 || !all(true, 1, 'a') || all(true, 0))
        return 1;
    if (kind('c') != 1 || kind(1.0) != 8)
        return 2;
    if (pick(3) != 6 || pick(1) != 20 || pick(2) != 3)
        return 3;
    return 0;
}
