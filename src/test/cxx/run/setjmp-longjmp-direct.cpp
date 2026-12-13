// [impl.clang] setjmp/longjmp: on x86_64-pc-windows-msvc the CRT's _setjmp gets the frame address as its second argument
#include <setjmp.h>
static jmp_buf jb;
static void jump() { longjmp(jb, 1); }
int main()
{
    if (setjmp(jb)) return 0;
    jump();
    return 5; // not reached
}
