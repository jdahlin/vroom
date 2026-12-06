// [ext:clang_vla] variably modified types at block scope: a pointer to a
// variable length array, a typedef and an alias of one, and casts and
// sizeof of such types.
char a[64];
int f(int n) {
    int (*p)[n] = 0;
    typedef int T[n];
    using U = int[n];
    int j = sizeof(*(char(*)[n])a);
    unsigned long k = sizeof(int[n]);
    return j + sizeof(T) + sizeof(U) + sizeof(*p) + k;
}
int sum(int n, int (*rows)[4]) {
    auto q = reinterpret_cast<int(*)[n]>(rows);
    int s = 0;
    for (int i = 0; i < n; i++) s += q[1][i];
    return s;
}
int typedef_bound(int n) {
    typedef char B[n];
    n = 1;
    return sizeof(B);
}
// a typedef's bound is evaluated each time its declaration is reached
int loop(int n) {
    int s = 0;
    for (int i = 1; i <= n; i++) {
        typedef char B[i];
        using C = short[i];
        s += sizeof(B) + sizeof(C);
    }
    return s;
}
constexpr int pointer_in_constexpr(int n) {
    int (*p)[n] = 0;
    return p == 0;
}
static_assert(pointer_in_constexpr(3), "");
int main() {
    if (loop(4) != 30) return 4;
    if (f(3) != 3 + 12 + 12 + 12 + 12) return 1;
    int rows[2][4] = {{1, 2, 3, 4}, {5, 6, 7, 8}};
    if (sum(4, rows) != 26) return 2;
    if (typedef_bound(7) != 7) return 3;
    return 0;
}
