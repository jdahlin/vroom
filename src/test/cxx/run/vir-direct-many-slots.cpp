/* cxx-run-vflags: -fvir-cxx=only */
/* doc/PLAN-cxx-vir.md: a function built as VIR from the analysis with more
   than 1024 slots, past which the frame's slot colouring keeps each alone:
   every slot its own bytes (a proposed offset of 0 put them all at one) */
#define V2(c) volatile int v##c = c;
#define V1(c) V2(c)
#define V V1(__COUNTER__)
#define X8 V V V V V V V V
#define X64 X8 X8 X8 X8 X8 X8 X8 X8
#define X512 X64 X64 X64 X64 X64 X64 X64 X64
int many()
{
    X512 X512 X8
    int bad = 0;
    if (v0 != 0)
        bad |= 1;
    if (v517 != 517)
        bad |= 2;
    if (v1031 != 1031)
        bad |= 4;
    return bad;
}
int main()
{
    return many();
}
