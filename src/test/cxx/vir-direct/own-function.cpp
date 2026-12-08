// A function with an x86 header function's name is an ordinary call with
// another number of parameters, and on arm64 (bench/vcc-vir-x86.py).
extern "C" void _mm_pause(int);
extern "C" void _mm_sfence(void);
void calls()
{
    _mm_pause(1);
#ifndef __x86_64__
    _mm_sfence();
#endif
}
