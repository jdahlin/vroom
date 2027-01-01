/* The frame's address read in a function that is inlined (vir/inline.cpp shape_of): inside the caller's stack, and
   deeper calls are further down. */
int printf(const char *, ...);

static inline unsigned long stack_pointer(void) { return (unsigned long)__builtin_frame_address(0); }

__attribute__((noinline)) static int deeper(unsigned long above, int depth)
{
    volatile char room[64];
    room[depth] = 1;
    const unsigned long here = stack_pointer();
    if (here >= above)
        return 1;
    return depth ? deeper(here, depth - 1) + room[depth] - 1 : 0;
}

__attribute__((noinline)) static int with_locals(int count)
{
    int values[16], sum = 0;
    for (int i = 0; i < 16; i++)
        values[i] = i * count;
    const unsigned long here = stack_pointer(), first = (unsigned long)&values[0];
    const unsigned long apart = here > first ? here - first : first - here;
    for (int i = 0; i < 16; i++)
        sum += values[i];
    return sum == 120 * count && apart < 4096;
}

int main(void)
{
    printf("%d %d\n", deeper(~0ul, 20), with_locals(3));
    return 0;
}
