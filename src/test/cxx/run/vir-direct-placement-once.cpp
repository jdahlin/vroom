// [expr.new]/28: a placement argument is evaluated once, also where a later
// one cannot be kept for the deallocation function
/* cxx-run-flags: -fexceptions */
/* cxx-run-vflags: -fvir-cxx=only */
#include <stddef.h>
#include <stdio.h>
struct Tag { int v; };
static unsigned char storage[64];
static int calls;
static int next() { return ++calls; }
void *operator new(size_t, int, Tag) noexcept { return storage; }
void operator delete(void *, int, Tag) noexcept {}
struct T { T() noexcept {} };

int main()
{
    new (next(), Tag{1}) T;
    printf("%d\n", calls);
}
