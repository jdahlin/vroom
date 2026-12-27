/* cxx-run-flags: -std=c++20 */
/* [temp.deduct]/8: access is checked as part of the substitution: a private
   constructor in a default template argument fails the deduction, also in a
   base-clause, whose own names' access is checked later ([class.access]/7)
   (Boost.TypeTraits' is_default_constructible) */
struct Yes { char c; };
struct No { char c[2]; };
struct Try {
    template <class T, typename = decltype(T())> static Yes test(int);
    template <class> static No test(...);
};
template <bool B> struct Constant { static constexpr bool value = B; };
template <class T>
struct Constructible : Constant<sizeof(Try::test<T>(0)) == sizeof(Yes)> {};
class Private { Private(); };
class Protected { protected: Protected(); };
struct Public {};
int main()
{
    return Constructible<Private>::value || Constructible<Protected>::value ||
           !Constructible<Public>::value;
}
