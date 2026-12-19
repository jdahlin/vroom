//% flags -std=c++23
// [stmt.if]/2-3, [stmt.switch]/4,7 and P1938R3. Each selection owns its
// names and case labels. The immediate arm can use the enclosing condition.
consteval int twice(int n) { return 2 * n; }

template<bool Take>
constexpr auto select(int n)
{
    if constexpr (constexpr bool take = Take) {
        switch (int x = n + take; int key = x) {
        case 2:
            switch (key) {
            case 2: break;
            default: return -1;
            }
            if !consteval { return key + 1; }
            else { return twice(key); }
        default: return 0;
        }
    } else {
        return 2L;
    }
}

static_assert(select<true>(1) == 4);
static_assert(select<true>(2) == 0);
static_assert(sizeof(select<false>(1)) == sizeof(long));

int main()
{
    int key = 7;
    int calls = 0;
    if (int key = ++calls; key != 1)
        return 1;
    else if (select<true>(key) != 3)
        return 2;
    if (int local = calls; local != 1)
        return 3;
    int local = key;
    return local != 7 || calls != 1 || select<false>(1) != 2;
}
