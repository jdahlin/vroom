/* cxx-run-flags: -std=c++20 -fsema2 */
/* [stmt.if]/2: the discarded substatement of a constexpr if, in a
   template not instantiated */
template<class T, int N> struct P {
    static int f() {
        if constexpr (N > 1)
            return T::big();
        else if constexpr (sizeof(T) == 0)
            return T::none();
        else
            return N;
    }
};
struct Big { static int big() { return 40; } };
struct Small {};
int main() {
    int r = 0;
    if constexpr (sizeof(int) == 4) r = 2;
    else r = 100;
    if constexpr (false) r = 200;
    if constexpr (int x = 3; true) r += x;
    return P<Big, 2>::f() + P<Small, 1>::f() + r == 46 ? 0 : 1;
}
