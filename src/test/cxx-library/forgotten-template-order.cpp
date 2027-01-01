// a template whose header comes behind its use
// refused 'array' is declared in <array>, which is included after this
#include <map>

using Two = std::array<int, 2>;

#include <array>

int main()
{
    return sizeof(Two) == 2 * sizeof(int) ? 0 : 1;
}
