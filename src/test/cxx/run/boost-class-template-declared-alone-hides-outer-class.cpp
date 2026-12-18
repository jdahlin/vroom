/* [basic.scope.pdecl]/7: template <int N> struct unused; declares the class
   template in its own namespace, whatever an enclosing namespace's class of
   that name is (boost phoenix's detail::unused beside phoenix::unused). */
namespace outer {
struct unused {};
namespace detail {
template <int N>
struct unused;
template <typename T0 = unused<0>, typename T1 = unused<1> >
struct pair_of
{
    typedef char (&one)[1];
};
} // namespace detail
} // namespace outer
int main()
{
    outer::unused u;
    outer::detail::pair_of<> p;
    (void)u;
    (void)p;
    return sizeof(outer::detail::pair_of<>::one) == 1 ? 0 : 1;
}
