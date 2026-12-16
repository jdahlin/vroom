/* [expr.pre.incr]/1: ++ on a pointer to a class template specialization
   nothing has instantiated yet is fine: the specialization is completed where
   its completeness matters ([temp.inst]/1).  A range-for over an
   initializer_list<E<char>> steps such a pointer. */
template <class T> struct E {
    unsigned long first;
    T v;
};
extern const E<char> table[2];
unsigned long sum(const E<char> *p, const E<char> *end)
{
    unsigned long n = 0;
    for (; p != end; ++p)
        n += p->first;
    return n;
}
const E<char> table[2] = {{1, 2}, {2, 3}};
int main()
{
    if (sum(table, table + 2) != 3)
        return 1;
    return 0;
}
