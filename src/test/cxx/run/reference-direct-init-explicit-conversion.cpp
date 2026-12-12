/* cxx-run-flags: -std=c++11 */
// [over.match.ref]/1.1: a direct-initialization of a reference considers
// explicit conversion functions too: int &i(r) binds to what
// operator int &() returns.
struct Ref {
  int *p;
  explicit operator int &() { return *p; }
};

int main() {
  int x = 4;
  Ref r = {&x};
  int &i(r);
  i += 3;
  if (x != 7)
    return 1;
  int &j(r);
  if (&j != &x)
    return 2;
  return 0;
}
