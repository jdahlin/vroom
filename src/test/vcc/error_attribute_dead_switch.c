/* A branch that is never taken but holds a switch with case labels (qemu's ldst_atomicity.c.inc: if (HAVE_CMPXCHG128)
   { ... switch (s2) { case 1 ... 7: store_whole_le16(...) ...) is dropped whole: those labels are entered only
   through their own switch, so an error() function it calls is never reached, as clang -O2. */
void qnr(void) __attribute__((error("code path is reachable"), noreturn));

static int total;
static void sink(int v) { total += v; }

static unsigned long whole(int size, long a)
{
    while (!(0))
        qnr();
    sink(size);
    return (unsigned long)a;
}

static void f(int sel, long v, int s2)
{
    switch (sel) {
    case -1:
        if (0) {
            switch (s2) {
            case 1 ... 7:
                sink((int)whole(s2, v));
                break;
            case 9:
                whole(s2, v);
                break;
            default:
                sink(0);
            }
            return;
        }
        break;
    case 2:
        sink(2);
        break;
    }
    sink(3);
}

int main(void)
{
    f(2, 0, 0);
    return total != 5;
}
