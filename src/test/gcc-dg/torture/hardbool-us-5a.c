/*% xfail stage=signal why=the hardbool attribute: GCC's alone */
/* { dg-do run } */
/* { dg-options "-w" } */

#define falseval 0xa55a

#include "hardbool-us.c"
