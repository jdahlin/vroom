// [expr.const]/11, [basic.start.static]/2: an address constant that adds a
// const variable (read as its value) to an array: constant initialization.
const unsigned long N = 2;
const int M = 1;
int a[8];
int *p = &a[N];
int *q = a + N + M;
int *r = &a[N + M];
const int *end = &a[sizeof a / sizeof a[0]];
int main() {
  if (p != a + 2)
    return 1;
  if (q != a + 3 || r != a + 3)
    return 2;
  if (end != a + 8)
    return 3;
  return 0;
}
