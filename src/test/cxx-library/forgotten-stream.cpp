// a class that <iosfwd> declares and no more
// refused which is not included [-Wmissing-include]
// refused is declared in <sstream>
#include <string>

int main()
{
    std::ostringstream text;
    text << 3;
    return 0;
}
