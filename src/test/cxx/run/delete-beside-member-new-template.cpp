/* cxx-run-flags: -std=c++98 */
/* [class.free]/1: a class with an allocation function template beside
   its usual operator delete; a template is never a usual deallocation
   function */
#include <stddef.h>
extern "C" void *malloc(size_t);
extern "C" void free(void *);
static int deleted = 0;
struct S {
    virtual ~S() {}
    void *operator new(size_t size) { return malloc(size); }
    template <class T> void *operator new(size_t size, int, T *);
    void operator delete(void *p) { deleted++; free(p); }
    template <class T> void operator delete(void *, int, T *);
};
int main()
{
    S *a = new S;
    delete a;
    if (deleted != 1)
        return 1;
    return 0;
}
