// A GNU statement expression in a constant evaluation: its statements run,
// its last expression is the value.
constexpr int g(int k) { return ({ int y = k; y += 2; y; }); }
static_assert(g(3) == 5);
constexpr int sum(int n) {
    return ({
        int s = 0;
        for (int i = 0; i < n; i++) s += i;
        s;
    });
}
constexpr int table[] = {g(1), sum(4)};
int main() {
    if (table[0] != 3 || table[1] != 6) return 1;
    return 0;
}
