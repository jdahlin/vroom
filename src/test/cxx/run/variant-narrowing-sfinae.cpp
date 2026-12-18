// clang: a narrowing conversion in list-initialization during substitution is
// a substitution failure, also in a system header (libc++'s and libstdc++'s
// variant converting constructor): a size_t flag does not become an int
/* cxx-run-flags: -isystem src/test/cxx/run/system-headers */
#include <narrowing-overload.h>

struct FlagValue {
    operator unsigned long() const { return 1; }
};
static_assert(sizeof(selected<unsigned long>(0)) == sizeof(char));
static_assert(sizeof(selected<FlagValue>(0)) == sizeof(char));
static_assert(sizeof(selected<int>(0)) == sizeof(int));
int main() { return 0; }
