/* [basic.scope.scope]/5 (P2169, C++26): variables, structured bindings and data
   members named _ may be declared again in one scope; the last use before a
   second declaration names the one there is */
/* cxx-run-flags: -std=c++26 */
struct Counter {
    int &count;
    explicit Counter(int &c) : count(c) { count++; }
    ~Counter() { count -= 10; }
};
struct Pair {
    int a, b;
};
struct Padded {
    int _;
    int value;
    int _;
};
int main()
{
    int count = 0;
    {
        Counter _(count);
        if (_.count != 1)
            return 1;
        Counter _(count);
        auto [_, x] = Pair{1, 2};
        if (count != 2 || x != 2)
            return 2;
        {
            int _ = 4;
            if (_ != 4)
                return 3;
        }
    }
    if (count != 2 - 20)
        return 4;
    Padded p{1, 2, 3};
    if (p.value != 2 || sizeof(Padded) != 12)
        return 5;
    return 0;
}
