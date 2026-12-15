/* cxx-run-flags: -std=c++20 */
/* [temp.param]/4: a type-constraint C names a concept whose later
   parameters have default template-arguments (three_way_comparable<T,
   Cat = partially_ordered>): C<T> is C<T, default>. */
template <class T, class U = int> concept SameSizeAs = sizeof(T) == sizeof(U);
template <SameSizeAs T> int pick(T) { return 1; }
template <class T> requires (!SameSizeAs<T>) int pick(T) { return 2; }
template <SameSizeAs T> struct Box { static constexpr int tag = 10; };
int main()
{
    if (pick(1) != 1)
        return 1;
    if (pick('c') != 2)
        return 2;
    if (Box<unsigned>::tag != 10)
        return 3;
    return 0;
}
