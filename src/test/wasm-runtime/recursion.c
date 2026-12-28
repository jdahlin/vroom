/* unbounded recursion: the stack's end is a fault, not a hang or a dead launcher */
volatile int depth_limit = 0;

__attribute__((noinline)) int descend(int depth)
{
    volatile char frame[4096];
    frame[0] = (char)depth;
    if (depth_limit && depth > depth_limit)
        return frame[0];
    return descend(depth + 1) + frame[0];
}

int main(void)
{
    return descend(0) & 1;
}
