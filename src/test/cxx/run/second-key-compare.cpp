// Records that are ordered by two keys: the second is loaded with the first, and a search has no branch on either.
struct Entry {
    unsigned long first, second;
    int value;
};
static bool less(const Entry &a, const Entry &b)
{
    if (a.first != b.first)
        return a.first < b.first;
    return a.second < b.second;
}
[[gnu::noinline]] bool before(const Entry &a, const Entry &b)
{
    return less(a, b);
}
[[gnu::noinline]] const Entry *search(const Entry *at, long count, const Entry &key)
{
    while (count) {
        const long half = count >> 1;
        const Entry *middle = at + half;
        if (less(*middle, key)) {
            at = middle + 1;
            count -= half + 1;
        } else {
            count = half;
        }
    }
    return at;
}
int main()
{
    static const Entry table[7] = {{1, 5, 0},   {1, 9, 1},   {2, 0, 2},  {2, ~0ul, 3},
                                   {7, 1, 4}, {7, 3, 5}, {~0ul, 0, 6}};
    for (const Entry &a : table)
        for (const Entry &b : table)
            if (before(a, b) != (a.value < b.value))
                return 1;
    for (int i = 0; i < 7; i++) {
        if (search(table, 7, table[i]) != table + i)
            return 2;
        const Entry behind = {table[i].first, table[i].second + 1, 0};
        if (table[i].second != ~0ul && search(table, 7, behind) != table + i + 1)
            return 3;
    }
    return 0;
}
