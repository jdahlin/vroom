/*% xfail stage=link why=GCC's interprocedural bit propagation folds the call of link_error away; clang and vcc leave it */
/* { dg-do run } */
/* { dg-options "-fpermissive -O2 -w -fipa-bit-cp"  } */
static int
__attribute__ ((noinline))
test (int a)
{
   if (!(a&2))
     link_error ();
}
main()
{
  test (2);
  test (3);
  test (6);
  return 0;
}
