// refused 'ios_base' is declared in <ios>, which is not included
// refused 'wint_t' is declared in <cwchar>, which is not included
#include <streambuf>
#include <type_traits>

int begin(std::streambuf &b)
{
    return b.pubseekoff(0, std::ios_base::beg) == 0;
}
static_assert(std::is_same<std::wint_t, unsigned>::value);
int main()
{
}
