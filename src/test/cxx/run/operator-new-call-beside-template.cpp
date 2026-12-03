/* [over.oper]/1, /6: a call of ::operator new(n) beside a global operator
   new template is not bound by /6's class or enumeration parameter rule
   (libc++'s allocator<T>::allocate with LLVM's Allocator.h) */
#include <stddef.h>
#include <stdlib.h>
struct Alloc { char buf[64]; size_t used = 0; void *get(size_t n) { void *p = buf + used; used += n; return p; } };
template <class A> void *operator new(size_t n, A &a) { return a.get(n); }
int main() {
  Alloc a;
  int *p = new (a) int(5);
  void *q = ::operator new(16);
  ::operator delete(q);
  return *p == 5 && a.used == sizeof(int) ? 0 : 1;
}
