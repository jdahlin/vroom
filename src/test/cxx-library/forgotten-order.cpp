// a header that comes behind the use, and one of the system's that nobody included
// refused 'uint32_t' is declared in <cstdint>, which is included after this
// refused 'pthread_t' is declared in <pthread.h>, which is not included
#include <assert.h>

struct Count {
    uint32_t operator++()
    {
        return ++n;
    }
    uint32_t n = 0;
};
using Thread = pthread_t;

#include <cstdint>

int main()
{
    Count c;
    Thread t{};
    assert(++c == 1 && !t);
}
