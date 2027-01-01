// since 20
// refused the type of this argument has no std::formatter
// refused call to consteval function 'basic_format_string' is not a constant
#include <format>
#include <string>

struct Point {
    int x, y;
};
int main()
{
    std::string s = std::format("{}", Point{1, 2});
    s += std::format("{} {}", 1);
    return s.empty();
}
