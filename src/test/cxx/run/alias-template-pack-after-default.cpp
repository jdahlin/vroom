/* [temp.param]/14: a template parameter pack may follow a parameter with a
   default in an alias template (LLVM's all_types_equal<T = void, Ts...>). */
#include <stdio.h>

template <typename T, typename... Ts> struct count {
    static const int value = 1 + sizeof...(Ts);
};
template <typename T = void, typename... Ts> using counted = count<T, Ts...>;
template <int N = 3, int... Ns> struct total {
    static const int value = N;
};
template <int N = 3, int... Ns> using totalled = total<N, Ns...>;

int main()
{
    printf("%d %d %d\n", counted<>::value, counted<int, char, long>::value,
           totalled<>::value);
    return 0;
}
