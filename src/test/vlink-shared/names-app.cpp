// What names.version exports of names.cpp, by dlopen of the library in argv[1]: extern "C++" matches demangled
// names, a quoted one exactly (a * in it is no wildcard) and one without quotes as a pattern, which a local exact name
// wins over.
#include <dlfcn.h>
#include <stdio.h>
int main(int, char **argv)
{
    static const struct {
        const char *symbol;
        bool exported;
    } cases[] = {
        {"_ZN6engine5startEiPPc", true},
        {"_ZN6engine5startEPNS_6ObjectE", false},
        {"_ZN6engine7Manager6sharedEv", true},
        {"_ZN6engine7Manager3useEPNS_6ObjectERKS1_", true},
        {"_ZN6engine12helper_firstEv", true},
        {"_ZN6engine13helper_secondEl", false},
        {"_ZN6engine15helper_fallbackEv", false},
        {"c_star", true},
        {"c_starry", false},
    };
    void *library = dlopen(argv[1], RTLD_NOW);
    if (!library) {
        puts(dlerror());
        return 1;
    }
    int failures = 0;
    for (const auto &each : cases)
        if ((dlsym(library, each.symbol) != nullptr) != each.exported) {
            printf("%s: expected exported=%d\n", each.symbol, each.exported);
            failures++;
        }
    return failures;
}
