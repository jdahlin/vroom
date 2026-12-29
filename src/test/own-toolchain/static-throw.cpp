//% xfail kind=max_align_t bug=T-own-toolchain
//% flags -static
#include <string>
#include <vector>

int main()
{
    try {
        std::vector<std::string>().at(1);
    } catch (const std::exception &) {
        return 0;
    }
    return 1;
}
