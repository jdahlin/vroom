//% flags -std=c++20
#define B(a, b) a.nope + b
#define ID(x) x
#define A(x) f(x, 1)
struct S {} s; int f(int);
int x = B(s,
   2);
int y = ID(
  s.nope2);
int z = A(
  3
);
int w = ID(ID(
  s.nope3));
void g() {
  ID(
   x);
  A(
    f(1));
}
