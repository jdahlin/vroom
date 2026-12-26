/*% xfail stage=signal why=the counted_by attribute's forms that clang does not take */
/* Test the attribute counted_by for pointer field and its usage in
 * __builtin_dynamic_object_size.  */ 
/* { dg-do run } */
/* { dg-options "-O2" } */
union A {
  int a;
  float b;
};
#define PTR_TYPE union A 
#include "pointer-counted-by-4.c"
