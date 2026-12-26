/*% xfail stage=signal why=the hardbool attribute: GCC's alone */
/* { dg-do run } */
/* { dg-options "-w" } */

#define falseval 0x5aa5

#include "hardbool-s.c"
