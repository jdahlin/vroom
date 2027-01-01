/* A way out that needs no frame, but whose fence is written below %rsp, has the function's frame after all: its unwind rows
 * are those of the frame, which the return in front of it ended.
 *
 * Why: the rows said that the frame was gone, and a debugger or profiler that stopped there followed the wrong return address.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * MATCH: early: \tretq\n\t\.cfi_restore_state
 * MATCH: early: lock
 */
int g(int);
int early(int *p, int n)
{
    if (__builtin_expect(!p, 0)) {
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        return n;
    }
    int a = g(p[0]), b = g(p[1]), c = g(p[2]);
    return a * b + c * n + g(a + n);
}
