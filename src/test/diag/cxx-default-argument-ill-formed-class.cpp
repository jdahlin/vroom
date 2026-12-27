/* diag-flags: -std=c++11 */
/* [temp.inst]/12: a call that needs a default argument whose type is an
   ill-formed specialization is ill-formed */
template <typename T> struct Error
{
    using type = typename T::type;
};
template <int N> struct D
{
    D(Error<int[N]> = {});
    D(int, int);
};
D<1> d;
D<2> ok(1, 2);
