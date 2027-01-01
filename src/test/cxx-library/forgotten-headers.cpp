// A program that forgot its headers is told which (src/vroom/forgotten-headers.h).
// refused 'ostringstream' is declared in <sstream>, which is not included [-Wmissing-include]
// refused 'printf' is declared in <cstdio>, which is not included [-Wmissing-include]
#include <map>

int main()
{
    std::ostringstream text;
    printf("3");
    return 0;
}
