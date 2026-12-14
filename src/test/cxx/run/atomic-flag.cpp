// [ext:gnu_atomic_builtins] __atomic_test_and_set and __atomic_clear on a
// flag byte: the first test_and_set gives false, the next true, clear
// resets it.
int main()
{
    char flag = 0;
    if (__atomic_test_and_set(&flag, __ATOMIC_SEQ_CST))
        return 1;
    if (flag != 1)
        return 2;
    if (!__atomic_test_and_set(&flag, __ATOMIC_ACQUIRE))
        return 3;
    __atomic_clear(&flag, __ATOMIC_RELEASE);
    if (flag != 0)
        return 4;
    if (__atomic_test_and_set(&flag, __ATOMIC_SEQ_CST))
        return 5;
    return 0;
}
