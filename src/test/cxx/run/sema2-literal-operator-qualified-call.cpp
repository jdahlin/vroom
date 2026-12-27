/* cxx-run-flags: -std=c++20 */
/* [over.literal]/7: a literal operator called by its qualified
   literal-operator-id (Boost.Decimal's BOOST_DECIMAL_DETAIL_INT128_UINT128_C) */
namespace n { namespace lit {
constexpr decltype(sizeof(0)) long operator""_u(decltype(sizeof(0)) long v) { return v + 1; }
constexpr decltype(sizeof(0)) long operator""_s(const char *, decltype(sizeof(0)) n) { return n; }
} }
constexpr decltype(sizeof(0)) long a = n::lit::operator""_u(41);
static_assert(a == 42);
int main()
{
    using namespace n::lit;
    return n::lit::operator""_u(1) != 2 || operator""_u(2) != 3 || n::lit::operator""_s("abc", 3) != 3 || 5_u != 6;
}
