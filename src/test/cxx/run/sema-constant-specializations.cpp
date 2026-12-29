/* [temp.inst]/4: a member function of a class template's specialization and
   a function template's are defined where a constant expression needs them;
   P2564R3: one that calls a consteval function with no constant is an
   immediate function */
template <class T> struct Block {
    static constexpr int count() { return 32 / sizeof(T); }
    T lanes[count()];
    static constexpr int size = count() * 2;
};
static_assert(sizeof(Block<short>) == 32 && Block<short>::size == 32);

consteval int twice(int n) { return n * 2; }
template <class T> constexpr T doubled(T n)
{
    return static_cast<T>(twice(static_cast<int>(n)));
}
static_assert(doubled(4L) == 8);

template <class T> constexpr T power(T base, unsigned n)
{
    if (n == 0)
        return 1;
    return base * power(base, n - 1);
}
int table[power(3, 3)];

int main()
{
    int k = 5;
    if (doubled(21) != 42 || doubled(4L) != 8 || power(k, 3) != 125)
        return 1;
    if (sizeof table != 27 * sizeof(int) || sizeof(Block<long long>) != 32)
        return 2;
    return 0;
}
