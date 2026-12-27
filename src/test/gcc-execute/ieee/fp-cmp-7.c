/*% xfail stage=link why=folds a comparison with infinity under -ffinite-math-only's rules: clang leaves it too */
/* { dg-do run }
   { dg-additional-options "-fno-trapping-math" } */

extern void link_error ();

void foo(double x)
{
  if (x > __builtin_inf())
    link_error ();
}

int main ()
{
  foo (1.0);
  return 0;
}

