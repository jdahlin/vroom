/* cxx-run-vflags: -fvir-cxx=only */
// the direct VIR builder: x86-64's header functions that are declared and
// never defined (_mm_pause) are instructions, not calls
#include <stdio.h>
#ifdef __x86_64__
extern "C" void _mm_pause(void);
extern "C" void _mm_sfence(void);
static void relax()
{
    _mm_pause();
    _mm_sfence();
}
#else
static void relax()
{
}
#endif

int main()
{
    relax();
    puts("relaxed");
    return 0;
}
