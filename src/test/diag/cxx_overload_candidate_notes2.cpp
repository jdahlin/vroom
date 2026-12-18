struct A {};
void f(int, int = 0);
void f(double *, int = 0);
void g(void (*)() noexcept);
void g(int *);
void h(int);
void h(char *);
void test(A a, _Complex double z)
{
  f(a);
  g((void (*)())0);
  h(z);
}
