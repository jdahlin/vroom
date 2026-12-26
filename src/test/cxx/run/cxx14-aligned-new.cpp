/* cxx-run-requires: os!=windows */
/* (posix_memalign) */
/* [diff.cpp14.expr]: before C++17 an over-aligned type is allocated by the
   ordinary operator new; before C++14 no size is given to operator delete */
//% flags -std=c++11
extern "C" {
int posix_memalign(void **, __SIZE_TYPE__, __SIZE_TYPE__);
void free(void *);
}
static int plain, deleted;
void *operator new(__SIZE_TYPE__ size)
{
    plain++;
    void *made;
    if (posix_memalign(&made, 64, size))
        __builtin_abort();
    return made;
}
void operator delete(void *p) noexcept
{
    deleted++;
    free(p);
}
struct alignas(64) Wide {
    char bytes[64];
};
int main()
{
    Wide *w = new Wide;
    delete w;
    int *i = new int;
    delete i;
    if (plain != 2 || deleted != 2)
        return 1;
    return 0;
}
