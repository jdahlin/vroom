/* Two boxes' overlap in a loop: the array's address is made once, in front of the loop.
 *
 * Why: the pass for such compares made the addresses of its loads again from the symbol, inside the loop, so
 * each round had an lea of it, a copy and a jump back (the speed suite's boxes).
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -fno-unroll-loops -fno-vectorize
 * TEXT: hits: \tcmpps
 * WITHOUT: hits: jmp
 * NO-TEXT: hits: boxes\(%rip\)(.|\n)*boxes\(%rip\)
 */
struct Box {
    float left, top, right, bottom;
};
static Box boxes[400];
void set(int i, const Box &b)
{
    boxes[i] = b;
}
extern "C" unsigned long hits(unsigned long n)
{
    for (int k = 0; k < 400; k += 4)
        for (int i = 0; i < 400; i++) {
            const Box &a = boxes[k], &b = boxes[i];
            float left = a.left > b.left ? a.left : b.left;
            float top = a.top > b.top ? a.top : b.top;
            float right = a.right < b.right ? a.right : b.right;
            float bottom = a.bottom < b.bottom ? a.bottom : b.bottom;
            n += left < right && top < bottom;
        }
    return n;
}
