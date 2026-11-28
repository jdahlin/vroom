// [over.over]/1: &::operator new[] and &::operator delete[] name one of the
// global allocation functions chosen by the target type (a function pointer
// parameter); so does &::f of an overloaded global function.
typedef decltype(sizeof 0) size_t;
void *operator new[](size_t);
void *operator new[](size_t, const int &);
void operator delete[](void *) noexcept;
void operator delete[](void *, size_t) noexcept;
static int calls;
int f(int x) { return x + 1; }
int f(int x, int y) { return x + y; }
void *run(size_t n, void *(*alloc)(size_t), void (*dealloc)(void *)) {
  void *p = alloc(n);
  calls++;
  dealloc(p);
  calls++;
  return p;
}
int use(int (*g)(int)) { return g(2); }
int main() {
  run(4, &::operator new[], &::operator delete[]);
  if (calls != 2)
    return 1;
  if (use(&::f) != 3)
    return 2;
  return 0;
}
