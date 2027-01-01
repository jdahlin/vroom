// errors about something else, at names that the library has too: nothing is said of headers
// refused error:
// unsaid missing-include
#include <string>

int main()
{
    int count = 0;
    count = "text";
    std::string text = nullptr_t;
#if 0
    std::vector<int> numbers;
#endif
    return count;
}
