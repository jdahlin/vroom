struct WN {
    int value = 0;
    WN() = default;
    WN(int v) : value(v) {}
    operator int() const { return value; }
    template <class T> requires(__is_enum(T) || __is_class(T))
    operator T() const { return static_cast<T>(value); }
};
static const int table[3][4] = {{0, 1, 2, 3}, {4, 5, 6, 7}, {8, 9, 10, 11}};
int main()
{
    WN w(1);
    unsigned char c = 2;
    return table[w][c] == 6 ? 0 : 1;
}
