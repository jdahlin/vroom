//% xfail kind=max_align_t bug=T-own-toolchain
#include <iostream>
#include <map>
#include <sstream>
#include <string>

int main()
{
    std::map<std::string, int> words;
    std::istringstream text("a b a");
    for (std::string word; text >> word;)
        words[word]++;
    std::cout << words["a"] << std::endl;
    return words["a"] == 2 && words.size() == 2 ? 0 : 1;
}
