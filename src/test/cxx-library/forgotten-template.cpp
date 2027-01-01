// ... also where the name is no more than the beginning of a syntax error
// refused 'vector' is declared in <vector>, which is not included [-Wmissing-include]
#include <map>

int main()
{
    std::vector<int> numbers = {1, 2, 3};
    return 0;
}
