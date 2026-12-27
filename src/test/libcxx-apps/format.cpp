#include <format>
#include <string>
int main()
{
    std::string s = std::format("{}-{:>4}-{:x}", 4, "b", 255);
    return static_cast<int>(s.size());
}
