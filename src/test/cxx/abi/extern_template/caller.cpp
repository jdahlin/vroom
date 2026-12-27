/* abi-cxx-x86_64: also built and run for x86-64 Linux (vcc-abi.py) */
#include <stdio.h>

#define UNIT 10
#include "shared.h"

int main()
{
    Library<int> library;
    Library<int>::Nested nested;
    Library<int>::Nested *through = &nested;
    printf("inline member: %d\n", Library<int>::inline_member);
    printf("per thread: %d\n", Library<int>::per_thread);
    printf("constant: %d\n", *&Library<int>::constant);
    printf("nested member: %d\n", Library<int>::Nested::member);
    printf("functions: %d %d %d\n", library.outside(), nested.outside(),
           through->called());
    return 0;
}
