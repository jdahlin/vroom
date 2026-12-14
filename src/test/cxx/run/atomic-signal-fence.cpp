// __atomic_signal_fence and __c11_atomic_signal_fence: a barrier against a
// signal handler of the same thread; the program runs as the thread fence's.
static volatile int flag;
static int data;

int main()
{
    data = 5;
    __atomic_signal_fence(__ATOMIC_SEQ_CST);
    flag = 1;
    __c11_atomic_signal_fence(__ATOMIC_RELEASE);
    if (flag && data == 5)
        return 0;
    return 1;
}
