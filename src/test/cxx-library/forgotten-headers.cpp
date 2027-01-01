// A program that forgot its headers builds all the same, and is told of it (src/vroom/forgotten-headers.h).
// warns 'vector' is declared in <vector>, which is not included [-Wmissing-include]
#include <map>

int main()
{
    std::vector<int> numbers = {1, 2, 3};
    std::ostringstream text;
    text << numbers.size();
    const char *word = "abc";
    if (strlen(word) != 3 || text.str() != "3")
        return 1;
    printf("%s\n", text.str().c_str());
    return 0;
}
