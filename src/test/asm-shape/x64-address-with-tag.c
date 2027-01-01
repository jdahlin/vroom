/* A bit that is 0 in the address of an aligned variable is set by adding it: `(uintptr_t)&variable | 1` is one address.
 * With -fdirect-access-external-data that holds in a position-independent program for a variable defined elsewhere too.
 *
 * Why: CPython marks the references that it does not count by the lowest bit, and each bytecode that gives or tests True
 * or False computed `&_Py_TrueStruct | 1` with two or three instructions.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2 -O3
 * FLAGS: -fPIE -fdirect-access-external-data
 * MATCH: tagged: \tleaq\televen\+1\(%rip\)
 * NO-MATCH: tagged: \tor
 * MATCH: in_the_middle: \tleaq\televen\+10\(%rip\)
 * MATCH: beyond_alignment: \torq\t\$8,
 * MATCH: bytes: \torq\t\$1,
 * MATCH: in_function: \torq\t\$1,
 * MATCH: weak_one: weak@GOTPCREL
 * MATCH: in_own_file: \tleaq\town\+3\(%rip\)
 */
#include <stdint.h>
struct pair {
    long first, second;
};
extern struct pair eleven;
extern struct pair weak __attribute__((weak));
extern char text[3];
struct pair own = {1, 2};
int code(void);

int tagged(uintptr_t x)
{
    return x == ((uintptr_t)&eleven | 1);
}
uintptr_t in_the_middle(void)
{
    return (uintptr_t)&eleven.second | 2;
}
uintptr_t beyond_alignment(void)
{
    return (uintptr_t)&eleven | 8;
}
uintptr_t bytes(void)
{
    return (uintptr_t)text | 1;
}
uintptr_t in_function(void)
{
    return (uintptr_t)&code | 1;
}
uintptr_t weak_one(void)
{
    return (uintptr_t)&weak;
}
uintptr_t in_own_file(void)
{
    return (uintptr_t)&own | 3;
}
