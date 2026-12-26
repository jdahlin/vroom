/*% xfail stage=compile why=C2y's named loops: clang's 23 refuses this form too */
/* N3355 - Named loops.  */
/* { dg-do run } */
/* { dg-options "-std=gnu99" } */

#include "c2y-named-loops-4.c"
