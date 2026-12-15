/* [expr.pre.incr]/1: ++ on a pointer to a class template specialization
   nothing has instantiated yet is fine: the specialization is completed where
   its completeness matters ([temp.inst]/1).  A range-for over an
   initializer_list<E<char>> steps such a pointer. */
#include <initializer_list>
template <class T> struct E {
    unsigned long first;
    T v;
};
unsigned long sum(std::initializer_list<E<char>> es)
{
    unsigned long n = 0;
    for (const E<char> &e : es)
        n += e.first;
    return n;
}
int main()
{
    if (sum({{1, 2}, {2, 3}}) != 3)
        return 1;
    return 0;
}
