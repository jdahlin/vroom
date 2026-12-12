/* x86_64-pc-windows-msvc, built straight to VIR: a thread_local variable is reached through
   _tls_index and the TEB's ThreadLocalStoragePointer (one model), not %fs:0 */
static thread_local int counter = 5;
thread_local long wide_value = 7;
__attribute__((noinline)) static int bump(int by)
{
    counter += by;
    wide_value += by;
    return counter + static_cast<int>(wide_value);
}
int main()
{
    if (bump(1) != 6 + 8)
        return 1;
    return bump(2) == 8 + 10 ? 0 : 2;
}
