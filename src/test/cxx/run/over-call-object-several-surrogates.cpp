/* cxx-run-flags: -std=c++98 */
/* [over.call.object]/2: a class with several conversions to pointers to
   functions: the surrogate call function viable for the call is the one
   whose function takes the arguments and whose object parameter binds
   the object */
static int zero() { return 10; }
static int one(int a) { return 20 + a; }
static int two(int a, int b) { return 30 + a + b; }
struct S {
  typedef int (*f0)();
  typedef int (*f1)(int);
  typedef int (*f2)(int, int);
  operator f0() { return zero; }
  operator f1() { return one; }
  operator f2() const { return two; }
};
int main() {
  S s;
  const S cs = S();
  if (s() != 10) return 1;
  if (s(1) != 21) return 2;
  if (s(1, 2) != 33) return 3;
  if (cs(2, 2) != 34) return 4;
  return 0;
}
