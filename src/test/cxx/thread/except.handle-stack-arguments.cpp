/* A call with stack arguments inside a try: the unwinder enters the handler with the stack pointer as at the
   call, arguments pushed, so the function must not undo its frame with a fixed `add rsp`; control returns
   from the handler to the caller, [except.handle]/9.  (Here, not in run/: it needs the host's unwinder.) */
extern "C" int printf(const char *, ...);

struct thrown {};

__attribute__((noinline)) static long seven(long a, long b, long c, long d, long e, long f, long g)
{
    if (g == 7)
        throw thrown();
    return a + b + c + d + e + f + g;
}

__attribute__((noinline)) static int run(long g)
{
    try {
        return (int)seven(1, 2, 3, 4, 5, 6, g);
    } catch (thrown &) {
        return -1;
    }
}

int main()
{
    int r = run(7), s = run(8);

    printf("%d %d\n", r, s);
    return r == -1 && s == 29 ? 0 : 1;
}
