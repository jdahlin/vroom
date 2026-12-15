/* [temp.variadic]/7: a pack expansion among the initializer-clauses of a
   class aggregate's braced list. */
struct S {
    int a, b, c;
};
template <class... Ts> constexpr int second()
{
    S v = {sizeof(Ts)...};
    return v.b;
}
static_assert(second<int, char, long>() == 1);
int main()
{
    if (second<int, char, long>() != 1)
        return 1;
    if (second<char, long, int>() != sizeof(long))
        return 2;
    return 0;
}
