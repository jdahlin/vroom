/* __c11_atomic's value forms on a record of 8 and of 2 bytes: the value
   operands are objects, not their addresses (compare_exchange once swapped
   in the desired value's address). */
struct S { int a; short b, c; };
struct P { char a, b; };
_Atomic(struct S) x;
_Atomic(struct P) y;

__attribute__((noinline)) static int store_both(struct S d, struct P q)
{
  __c11_atomic_store(&x, d, 5);
  __c11_atomic_store(&y, q, 5);
  return 0;
}

int main(void)
{
  struct S e = {7, 8, 9};
  struct P f = {1, 2};
  store_both(e, f);
  if (!__c11_atomic_compare_exchange_strong(&x, &e, (struct S){10, 0, 1}, 5, 5))
    return 1;
  if (__c11_atomic_load(&x, 5).a != 10 || __c11_atomic_load(&x, 5).c != 1)
    return 2;
  if (__c11_atomic_compare_exchange_strong(&x, &e, e, 5, 5) || e.a != 10)
    return 3;
  if (__c11_atomic_exchange(&y, (struct P){3, 4}, 5).b != 2)
    return 4;
  if (!__c11_atomic_compare_exchange_strong(&y, &f, f, 5, 5))
    f = (struct P){0, 0};
  if (__c11_atomic_load(&y, 5).a != 3)
    return 5;
  return 0;
}
