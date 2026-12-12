/* [temp.class.order], [temp.over.link]/5 (CWG1315): of two partial
   specializations with the same expression of their parameters, the one
   that also fixes the third argument is more specialized and used. */
template <int I, int J, int K> struct B { enum { which = 0 }; };
template <int I, int K> struct B<I, I * 2, K> { enum { which = 1, value = K }; };
template <int I> struct B<I, I * 2, 2> { enum { which = 2, value = I }; };
int main()
{
    if (B<1, 2, 3>::which != 1 || B<1, 2, 3>::value != 3)
        return 1;
    if (B<5, 10, 2>::which != 2 || B<5, 10, 2>::value != 5)
        return 2;
    if (B<5, 11, 2>::which != 0)
        return 3;
    return 0;
}
