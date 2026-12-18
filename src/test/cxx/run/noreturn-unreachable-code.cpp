/* Code after a call of a noreturn function is not lowered, so what it names
   has no symbol: clang defines no Wrapped's constructor here. */
#include <stdlib.h>

template <class T> struct Wrapped {
    Wrapped(const T *p) : value(*p) {}
    ~Wrapped() {}
    T value;
};

[[noreturn]] static void leave(int status)
{
    exit(status);
}

__attribute__((noreturn)) static void leave_gnu(int status)
{
    exit(status);
}

Wrapped<char> never_made()
{
    leave(0);
    return "";
}

Wrapped<char> never_made_gnu()
{
    leave_gnu(0);
    return "";
}

int main()
{
    never_made();
    return 1;
}
