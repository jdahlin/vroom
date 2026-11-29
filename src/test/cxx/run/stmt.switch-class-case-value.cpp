// [stmt.switch]/2, [expr.const]/10: a case value of class type converted by
// its constexpr conversion function (V8's turboshaft representations).
enum class kind { word32, word64, other };
struct rep {
    kind k;
    constexpr operator kind() const { return k; }
};
struct number {
    int n;
    constexpr operator int() const { return n; }
};
constexpr rep word32() { return {kind::word32}; }
constexpr rep word64() { return {kind::word64}; }
int width(kind k)
{
    switch (k) {
    case word32():
        return 32;
    case word64():
        return 64;
    default:
        return 0;
    }
}
int pick(int i)
{
    switch (i) {
    case number{3}:
        return 1;
    case number{4} ... number{6}:
        return 2;
    }
    return 0;
}
enum letter { a = 1, b = 2 };
int unscoped(letter l)
{
    switch (l) {
    case number{1}:
        return 10;
    case b:
        return 20;
    }
    return 0;
}
int main()
{
    if (unscoped(a) != 10 || unscoped(b) != 20)
        return 3;
    if (width(kind::word32) != 32 || width(kind::word64) != 64 ||
        width(kind::other) != 0)
        return 1;
    if (pick(3) != 1 || pick(5) != 2 || pick(7) != 0)
        return 2;
    return 0;
}
