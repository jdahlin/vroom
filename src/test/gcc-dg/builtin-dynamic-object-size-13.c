/*% xfail stage=signal why=GCC's __builtin_object_size sees more than clang's and ours */
/* { dg-do run } */
/* { dg-options "-O2" } */

#define __builtin_object_size __builtin_dynamic_object_size
#include "builtin-object-size-13.c"
