/*% xfail stage=signal why=the hardbool attribute: GCC's alone */
/* { dg-do run } */
/* { dg-options "-w" } */

#define falseval 0x5a

#include "hardbool.c"
