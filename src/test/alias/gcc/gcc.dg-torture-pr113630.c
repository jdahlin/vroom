/* { dg-do run } */
/* { dg-additional-options "-fno-strict-aliasing" } */

/* gcc.dg/torture/pr113630.c is `#include "pr110799.c"`; that file is inlined here.  GCC's test
   puts the object at the end of a mapped page followed by a PROT_NONE one, so that a load of
   ((struct M *)p)->b that the compiler makes up faults.  This suite's runtime is bare metal (no
   mmap), so the object sits at the end of an array and only the result is checked. */
extern void abort(void);

struct S {
    int a;
};
struct M {
    int a, b;
};

int __attribute__((noipa))
f(struct S *p, int c, int d)
{
  int r;
  if (c)
    {
      if (d)
	r = p->a;
      else
	r = ((struct M*)p)->a;
    }
  else
    r = ((struct M*)p)->b;
  return r;
}

static char page[2 * 4096] __attribute__((aligned(4096)));

int main ()
{
  struct S *q = (struct S *)(page + 4096) - 1;
  q->a = 42;
  if (f (q, 1, 1) != 42)
    abort ();
  return 0;
}
